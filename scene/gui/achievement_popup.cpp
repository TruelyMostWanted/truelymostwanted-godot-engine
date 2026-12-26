/**************************************************************************/
/*  achievement_popup.cpp                                                 */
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

#include "achievement_popup.h"

#include "core/config/engine.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "scene/gui/achievement_item.h"
#include "scene/main/achievements_server.h"
#include "scene/main/toast_server.h"
#include "scene/theme/theme_db.h"

void AchievementPopup::_place() {
	static const LayoutPreset presets[] = { PRESET_TOP_LEFT, PRESET_TOP_RIGHT, PRESET_BOTTOM_RIGHT, PRESET_BOTTOM_LEFT };
	set_anchors_and_offsets_preset(presets[corner], PRESET_MODE_MINSIZE, theme_cache.margin);
}

void AchievementPopup::_fit() {
	refit_pending = false;
	if (!is_visible()) {
		return;
	}
	reset_size();
	_place();
}

void AchievementPopup::_minimum_size_changed() {
	// An anchored Control never shrinks by itself, so refit once (coalesced) when the minimum size changes.
	if (refit_pending || !is_visible()) {
		return;
	}
	refit_pending = true;
	callable_mp(this, &AchievementPopup::_fit).call_deferred();
}

void AchievementPopup::_show_next() {
	if (queue.is_empty()) {
		remaining = 0.0;
		item->set_achievement(StringName());
		set_process_internal(false);
		if (!Engine::get_singleton()->is_editor_hint()) {
			hide();
		}
		return;
	}
	const StringName id = queue[0];
	queue.remove_at(0);
	item->set_achievement(id);
	remaining = duration;
	show();
	reset_size();
	_place();
	set_process_internal(true);
}

void AchievementPopup::_unlocked(const StringName &p_id, bool p_from_sync) {
	if (!p_from_sync || show_synced) {
		show_achievement(p_id);
	}
}

// The same content as AchievementItem. The labels of ToastView translate it.
void AchievementPopup::_send_toast(const StringName &p_id) const {
	ToastServer *toasts = ToastServer::get_singleton();
	if (!toasts) {
		return;
	}
	Ref<ToastMessage> toast;
	toast.instantiate();
	toast->set_kind(ToastMessage::KIND_SUCCESS);
	toast->set_duration(TimeSpan::from_seconds(duration));
	toast->set_title(p_id);

	const AchievementsServer *server = AchievementsServer::get_singleton();
	const Ref<Achievement> achievement = server ? server->get_achievement(p_id) : Ref<Achievement>();
	if (achievement.is_valid()) {
		const bool unlocked = server->is_unlocked(p_id);
		toast->set_icon(!unlocked && achievement->get_icon_locked().is_valid() ? achievement->get_icon_locked() : achievement->get_icon());
		if (achievement->is_hidden() && !unlocked) {
			toast->set_title(achievement->get_hidden_text());
		} else {
			if (!achievement->get_display_name().is_empty()) {
				toast->set_title(achievement->get_display_name());
			}
			toast->set_text(achievement->get_description());
		}
	}
	toasts->push_toast(toast);
}

void AchievementPopup::show_achievement(const StringName &p_id) {
	if (show_as_toast) {
		_send_toast(p_id);
		return;
	}
	queue.push_back(p_id);
	if (remaining <= 0.0 && is_inside_tree()) {
		_show_next();
	}
}

StringName AchievementPopup::get_current_achievement() const {
	return remaining > 0.0 ? item->get_achievement() : StringName();
}

void AchievementPopup::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_ENTER_TREE: {
			AchievementsServer *server = AchievementsServer::get_singleton();
			if (server && !Engine::get_singleton()->is_editor_hint()) {
				server->connect(SNAME("achievement_unlocked"), callable_mp(this, &AchievementPopup::_unlocked));
			}
			if (!Engine::get_singleton()->is_editor_hint() && remaining <= 0.0) {
				if (queue.is_empty()) {
					hide();
				} else {
					_show_next();
				}
			}
		} break;
		case NOTIFICATION_EXIT_TREE: {
			AchievementsServer *server = AchievementsServer::get_singleton();
			if (server && !Engine::get_singleton()->is_editor_hint()) {
				server->disconnect(SNAME("achievement_unlocked"), callable_mp(this, &AchievementPopup::_unlocked));
			}
		} break;
		case NOTIFICATION_INTERNAL_PROCESS: {
			remaining -= get_process_delta_time();
			if (remaining <= 0.0) {
				_show_next();
			}
		} break;
		case NOTIFICATION_THEME_CHANGED: {
			if (is_inside_tree()) {
				_place();
			}
		} break;
	}
}

void AchievementPopup::set_corner(Corner p_corner) {
	ERR_FAIL_INDEX(int(p_corner), 4);
	corner = p_corner;
	if (is_inside_tree()) {
		_place();
	}
}

void AchievementPopup::set_duration(double p_duration) {
	duration = MAX(0.1, p_duration);
}

void AchievementPopup::set_show_synced(bool p_show_synced) {
	show_synced = p_show_synced;
}

void AchievementPopup::set_show_as_toast(bool p_show_as_toast) {
	if (show_as_toast == p_show_as_toast) {
		return;
	}
	show_as_toast = p_show_as_toast;
	if (!show_as_toast) {
		return; // What is sent already stays in ToastServer.
	}
	// The one on the screen moves too, its time could have just started.
	const StringName current = get_current_achievement();
	LocalVector<StringName> waiting;
	SWAP(waiting, queue);
	if (remaining > 0.0) {
		_show_next(); // Nothing waits, so the popup hides.
		_send_toast(current);
	}
	for (const StringName &id : waiting) {
		_send_toast(id);
	}
}

void AchievementPopup::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_corner", "corner"), &AchievementPopup::set_corner);
	ClassDB::bind_method(D_METHOD("get_corner"), &AchievementPopup::get_corner);
	ClassDB::bind_method(D_METHOD("set_duration", "duration"), &AchievementPopup::set_duration);
	ClassDB::bind_method(D_METHOD("get_duration"), &AchievementPopup::get_duration);
	ClassDB::bind_method(D_METHOD("set_show_synced", "show_synced"), &AchievementPopup::set_show_synced);
	ClassDB::bind_method(D_METHOD("is_showing_synced"), &AchievementPopup::is_showing_synced);
	ClassDB::bind_method(D_METHOD("set_show_as_toast", "value"), &AchievementPopup::set_show_as_toast);
	ClassDB::bind_method(D_METHOD("is_showing_as_toast"), &AchievementPopup::is_showing_as_toast);
	ClassDB::bind_method(D_METHOD("show_achievement", "id"), &AchievementPopup::show_achievement);
	ClassDB::bind_method(D_METHOD("get_current_achievement"), &AchievementPopup::get_current_achievement);
	ClassDB::bind_method(D_METHOD("get_queued_count"), &AchievementPopup::get_queued_count);

	ADD_PROPERTY(PropertyInfo(Variant::INT, "corner", PROPERTY_HINT_ENUM, "Top Left,Top Right,Bottom Right,Bottom Left"), "set_corner", "get_corner");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "duration", PROPERTY_HINT_RANGE, "0.1,60,0.1,or_greater,suffix:s"), "set_duration", "get_duration");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "show_synced"), "set_show_synced", "is_showing_synced");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "show_as_toast"), "set_show_as_toast", "is_showing_as_toast");

	BIND_THEME_ITEM(Theme::DATA_TYPE_CONSTANT, AchievementPopup, margin);
}

AchievementPopup::AchievementPopup() {
	item = memnew(AchievementItem);
	add_child(item, false, INTERNAL_MODE_FRONT);
	set_mouse_filter(MOUSE_FILTER_IGNORE);
	connect(SNAME("minimum_size_changed"), callable_mp(this, &AchievementPopup::_minimum_size_changed));
}
