/**************************************************************************/
/*  achievement_state.h                                                   */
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

#include "core/object/ref_counted.h"
#include "core/variant/variant.h"

// Read-only copy of the state of one achievement (#652): unlocked or not, when and how, and the progress of its
// conditions. `AchievementsServer` builds a state only on request, so changing it changes nothing in the server.
class AchievementState : public RefCounted {
	GDCLASS(AchievementState, RefCounted);

	friend class AchievementsServer;

	StringName id;
	bool unlocked = false;
	int64_t unlock_time = 0;
	double progress = 0.0;
	bool from_sync = false;
	PackedFloat64Array condition_values;
	PackedFloat64Array condition_goals;

protected:
	static void _bind_methods();

public:
	StringName get_id() const { return id; }
	bool is_unlocked() const { return unlocked; }
	int64_t get_unlock_time() const { return unlock_time; }
	double get_progress() const { return progress; }
	bool is_from_sync() const { return from_sync; }
	int get_condition_count() const { return condition_values.size(); }
	// `[current, goal]` of one condition, as AchievementsServer.get_condition_progress().
	PackedFloat64Array get_condition_progress(int p_index) const;
};
