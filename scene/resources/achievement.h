/**************************************************************************/
/*  achievement.h                                                         */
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

#include "core/io/resource.h"
#include "core/variant/binder_common.h"
#include "core/variant/typed_array.h"
#include "scene/resources/achievement_condition.h"
#include "scene/resources/texture.h"

// Definition of one achievement (#652): text, icons, grouping and the conditions on statistics that unlock it. Holds
// no state: `AchievementsServer` owns the unlock state of the achievements of its catalogs.
class Achievement : public Resource {
	GDCLASS(Achievement, Resource);

public:
	enum Match {
		MATCH_ALL,
		MATCH_ANY,
	};

private:
	StringName id;
	String display_name;
	String description;
	Ref<Texture2D> icon;
	Ref<Texture2D> icon_locked;
	bool hidden = false;
	String hidden_text = "???";
	String category;
	int order = 0;
	TypedArray<AchievementCondition> conditions;
	Match match_mode = MATCH_ALL;

protected:
	static void _bind_methods();

public:
	void set_id(const StringName &p_id);
	StringName get_id() const { return id; }
	void set_display_name(const String &p_display_name);
	String get_display_name() const { return display_name; }
	void set_description(const String &p_description);
	String get_description() const { return description; }
	void set_icon(const Ref<Texture2D> &p_icon);
	Ref<Texture2D> get_icon() const { return icon; }
	void set_icon_locked(const Ref<Texture2D> &p_icon_locked);
	Ref<Texture2D> get_icon_locked() const { return icon_locked; }
	void set_hidden(bool p_hidden);
	bool is_hidden() const { return hidden; }
	void set_hidden_text(const String &p_hidden_text);
	String get_hidden_text() const { return hidden_text; }
	void set_category(const String &p_category);
	String get_category() const { return category; }
	void set_order(int p_order);
	int get_order() const { return order; }
	void set_conditions(const TypedArray<AchievementCondition> &p_conditions);
	TypedArray<AchievementCondition> get_conditions() const { return conditions; }
	void set_match_mode(Match p_match_mode);
	Match get_match_mode() const { return match_mode; }
};

VARIANT_ENUM_CAST(Achievement::Match);
