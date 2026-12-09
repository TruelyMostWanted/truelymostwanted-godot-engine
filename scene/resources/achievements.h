/**************************************************************************/
/*  achievements.h                                                        */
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

#include "core/io/data_table.h"
#include "core/io/resource.h"
#include "core/variant/typed_array.h"
#include "scene/resources/achievement.h"

// The achievements of a game or a community pack (#659), as a resource file (`.tres`) or as `achievements.json` (`id`,
// `priority`, `entries` with the property names of Achievement). `AchievementsServer` loads them; the ids of a resource
// with an `id` get it as a prefix (`meatpack/meat_master`), the game resource has none. A condition names a statistic by
// its full id.
class Achievements : public Resource {
	GDCLASS(Achievements, Resource);

	StringName id;
	int priority = 0;
	TypedArray<Achievement> entries;

protected:
	static void _bind_methods();

public:
	void set_id(const StringName &p_id);
	StringName get_id() const { return id; }
	void set_priority(int p_priority);
	int get_priority() const { return priority; }
	void set_entries(const TypedArray<Achievement> &p_entries);
	TypedArray<Achievement> get_entries() const { return entries; }

	// `<id>/<p_local_id>`, or `p_local_id` for a resource without id.
	StringName get_prefixed_id(const StringName &p_local_id) const;

	// Replaces the content with the JSON text of an achievements.json. Icon paths are relative to `p_base_dir` or absolute.
	Error parse_json(const String &p_text, const String &p_base_dir = String());
	String to_json() const;

	// The entries as a table, one row per achievement (columns id, display_name, description, icon and icon_locked as
	// resource paths, hidden, hidden_text, category, order, match_mode "all" or "any", conditions as text). The text of
	// `conditions` is `<statistic id> <op> <value>` with `;` between conditions, `<op>` one of `== != < <= > >=`, for
	// example `games_played >= 1; meatpack/kills > 10`. `id` and `priority` of the resource are not part of the table.
	Ref<DataTable> to_data_table() const;
	// Replaces the entries by the rows of the table. A row with an id of an existing entry updates that entry; a row
	// without id is skipped. A condition text that does not parse, or an icon that does not load, keeps the old value of
	// that cell and makes the result ERR_PARSE_ERROR (a new achievement with such conditions is not added);
	// ERR_INVALID_DATA (nothing changed) for a missing `id` column, a double id or an unknown match_mode.
	Error set_from_data_table(const Ref<DataTable> &p_table);

	// The condition text of a list of conditions, and its inverse; `r_error` names the part that does not parse.
	static String conditions_to_text(const TypedArray<AchievementCondition> &p_conditions);
	static Error parse_conditions_text(const String &p_text, TypedArray<AchievementCondition> &r_conditions, String &r_error);
};
