/**************************************************************************/
/*  achievement_catalog.h                                                 */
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
#include "core/variant/typed_array.h"
#include "scene/resources/achievement.h"
#include "scene/resources/statistic.h"

// The statistics and achievements of a game or a community pack (#652), as a resource file (`.tres`) or as
// `achievements.json` (two arrays `statistics` and `achievements` with the property names). `AchievementsServer` loads
// catalogs; the ids of a catalog with an `id` get it as a prefix (`meatpack/meat_master`), the game catalog has none.
class AchievementCatalog : public Resource {
	GDCLASS(AchievementCatalog, Resource);

	StringName id;
	int priority = 0;
	TypedArray<Statistic> statistics;
	TypedArray<Achievement> achievements;

protected:
	static void _bind_methods();

public:
	void set_id(const StringName &p_id);
	StringName get_id() const { return id; }
	void set_priority(int p_priority);
	int get_priority() const { return priority; }
	void set_statistics(const TypedArray<Statistic> &p_statistics);
	TypedArray<Statistic> get_statistics() const { return statistics; }
	void set_achievements(const TypedArray<Achievement> &p_achievements);
	TypedArray<Achievement> get_achievements() const { return achievements; }

	// `<id>/<p_local_id>`, or `p_local_id` for a catalog without id.
	StringName get_prefixed_id(const StringName &p_local_id) const;

	// Replaces the content with the JSON text of an achievements.json. Icon paths are relative to `p_base_dir` or absolute.
	Error parse_json(const String &p_text, const String &p_base_dir = String());
	String to_json() const;
};
