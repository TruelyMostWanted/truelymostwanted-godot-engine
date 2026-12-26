/**************************************************************************/
/*  achievement_popup.h                                                   */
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

#include "scene/gui/panel_container.h"

class AchievementItem;

// Shows every unlock of AchievementsServer (#652) as an AchievementItem in a `corner` of the parent area for `duration`
// seconds, one after another. Unlocks from a store sync are shown only with `show_synced`. Hidden while idle in a game.
// With `show_as_toast` it stays hidden and sends them to ToastServer (#2571).
class AchievementPopup : public PanelContainer {
	GDCLASS(AchievementPopup, PanelContainer);

	Corner corner = CORNER_BOTTOM_RIGHT;
	double duration = 4.0;
	bool show_synced = false;
	bool show_as_toast = false;

	AchievementItem *item = nullptr;
	LocalVector<StringName> queue;
	double remaining = 0.0;

	struct ThemeCache {
		int margin = 0;
	} theme_cache;

	void _place();
	void _show_next();
	void _send_toast(const StringName &p_id) const;
	void _fit();
	void _minimum_size_changed();
	bool refit_pending = false;
	void _unlocked(const StringName &p_id, bool p_from_sync);

protected:
	void _notification(int p_what);
	static void _bind_methods();

public:
	void set_corner(Corner p_corner);
	Corner get_corner() const { return corner; }
	void set_duration(double p_duration);
	double get_duration() const { return duration; }
	void set_show_synced(bool p_show_synced);
	bool is_showing_synced() const { return show_synced; }
	void set_show_as_toast(bool p_show_as_toast);
	bool is_showing_as_toast() const { return show_as_toast; }

	// Queues an achievement; it shows when the ones before it are done.
	void show_achievement(const StringName &p_id);
	// The achievement on screen, or an empty id.
	StringName get_current_achievement() const;
	int get_queued_count() const { return queue.size(); }

	AchievementPopup();
};
