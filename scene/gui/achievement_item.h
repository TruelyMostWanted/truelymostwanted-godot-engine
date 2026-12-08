/**************************************************************************/
/*  achievement_item.h                                                    */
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

class AchievementProgressBar;
class HBoxContainer;
class Label;
class TextureRect;

// One achievement of AchievementsServer (#652): icon, name, description, progress and unlock date. A hidden locked
// achievement shows its `hidden_text`; a locked one without `icon_locked` shows `icon` with `icon_locked_modulate`.
// Updates on the signals of the server, never per frame.
class AchievementItem : public PanelContainer {
	GDCLASS(AchievementItem, PanelContainer);

	StringName achievement;

	HBoxContainer *row = nullptr;
	TextureRect *icon_rect = nullptr;
	Label *name_label = nullptr;
	Label *description_label = nullptr;
	AchievementProgressBar *progress_bar = nullptr;
	Label *date_label = nullptr;

	struct ThemeCache {
		int icon_size = 0;
		int separation = 0;
		Color icon_locked_modulate;
		Color description_color;
	} theme_cache;

	void _update();
	void _achievement_changed(const StringName &p_id);
	void _connect_server(bool p_connect);

protected:
	void _notification(int p_what);
	static void _bind_methods();

public:
	void set_achievement(const StringName &p_achievement);
	StringName get_achievement() const { return achievement; }

	AchievementItem();
};
