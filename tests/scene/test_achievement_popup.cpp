/**************************************************************************/
/*  test_achievement_popup.cpp                                            */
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

TEST_FORCE_LINK(test_achievement_popup)

#ifndef ADVANCED_GUI_DISABLED

#include "scene/gui/achievement_popup.h"
#include "scene/main/achievements_server.h"
#include "scene/main/scene_tree.h"
#include "scene/main/toast_server.h"
#include "scene/main/window.h"
#include "scene/resources/image_texture.h"
#include "tests/test_utils.h"

namespace TestAchievementPopup {

// The achievements "test_popup/thumb" and "test_popup/secret", a popup, and an empty queue of toasts.
struct Stage {
	AchievementsServer *server = AchievementsServer::get_singleton();
	ToastServer *toasts = ToastServer::get_singleton();
	AchievementPopup *popup = memnew(AchievementPopup);
	Ref<Achievement> thumb;

	Stage() {
		toasts->finish();
		server->set_save_path(TestUtils::get_temp_path("achievement_popup_missing.cfg"));
		thumb.instantiate();
		thumb->set_id("thumb");
		thumb->set_display_name("Green Thumb");
		thumb->set_description("Harvest 100 plants");
		Ref<ImageTexture> icon;
		icon.instantiate();
		thumb->set_icon(icon);
		Ref<Achievement> secret;
		secret.instantiate();
		secret->set_id("secret");
		secret->set_display_name("Secret name");
		secret->set_description("Secret text");
		secret->set_hidden(true);
		TypedArray<Achievement> entries;
		entries.push_back(thumb);
		entries.push_back(secret);
		Ref<Achievements> achievements;
		achievements.instantiate();
		achievements->set_id("test_popup");
		achievements->set_entries(entries);
		CHECK(server->add_achievements(achievements) == OK);
		SceneTree::get_singleton()->get_root()->add_child(popup);
	}

	~Stage() {
		memdelete(popup);
		server->reset("test_popup/thumb");
		server->unload_achievements("test_popup");
		toasts->finish();
	}

	Ref<ToastMessage> waiting(int p_index) const { return toasts->get_waiting_toasts()[p_index]; }
};

TEST_CASE("[SceneTree][AchievementPopup] REQ-20: with show_as_toast an unlock becomes a toast") {
	Stage stage;
	CHECK_FALSE(stage.popup->is_showing_as_toast());
	stage.popup->set_show_as_toast(true);
	CHECK(stage.popup->is_showing_as_toast());
	stage.popup->set_duration(2.5);

	stage.server->unlock("test_popup/thumb");
	CHECK_FALSE(stage.popup->is_visible());
	CHECK(stage.popup->get_current_achievement() == StringName());
	CHECK(stage.popup->get_queued_count() == 0);
	REQUIRE(stage.toasts->get_waiting_toasts().size() == 1);
	Ref<ToastMessage> toast = stage.waiting(0);
	CHECK(toast->get_title() == "Green Thumb");
	CHECK(toast->get_text() == "Harvest 100 plants");
	CHECK(toast->get_icon() == stage.thumb->get_icon());
	CHECK(toast->get_kind() == ToastMessage::KIND_SUCCESS);
	CHECK(toast->get_duration() == TimeSpan::from_seconds(2.5));

	// A locked secret stays a secret, and an unknown id shows as it is, both the same as in the popup.
	stage.popup->show_achievement("test_popup/secret");
	stage.popup->show_achievement("unknown");
	REQUIRE(stage.toasts->get_waiting_toasts().size() == 3);
	CHECK(stage.waiting(1)->get_title() == "???");
	CHECK(stage.waiting(1)->get_text().is_empty());
	CHECK(stage.waiting(2)->get_title() == "unknown");
}

TEST_CASE("[SceneTree][AchievementPopup] REQ-20: both directions of the switch lose nothing") {
	Stage stage;
	stage.popup->show_achievement("one");
	stage.popup->show_achievement("two");
	CHECK(stage.popup->is_visible());
	CHECK(stage.popup->get_queued_count() == 1);
	CHECK(stage.toasts->get_waiting_toasts().is_empty());

	stage.popup->set_show_as_toast(true);
	CHECK_FALSE(stage.popup->is_visible());
	CHECK(stage.popup->get_current_achievement() == StringName());
	CHECK(stage.popup->get_queued_count() == 0);
	REQUIRE(stage.toasts->get_waiting_toasts().size() == 2);
	CHECK(stage.waiting(0)->get_title() == "one");
	CHECK(stage.waiting(1)->get_title() == "two");

	stage.popup->set_show_as_toast(false);
	CHECK(stage.toasts->get_waiting_toasts().size() == 2);
	stage.popup->show_achievement("three");
	CHECK(stage.popup->is_visible());
	CHECK(stage.popup->get_current_achievement() == StringName("three"));
	CHECK(stage.toasts->get_waiting_toasts().size() == 2);
}

} // namespace TestAchievementPopup

#endif // ADVANCED_GUI_DISABLED
