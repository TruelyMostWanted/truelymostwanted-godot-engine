/**************************************************************************/
/*  achievement_state.cpp                                                 */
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

#include "achievement_state.h"

#include "core/object/class_db.h"

PackedFloat64Array AchievementState::get_condition_progress(int p_index) const {
	ERR_FAIL_INDEX_V(p_index, condition_values.size(), PackedFloat64Array());
	PackedFloat64Array result;
	result.push_back(condition_values[p_index]);
	result.push_back(condition_goals[p_index]);
	return result;
}

void AchievementState::_bind_methods() {
	ClassDB::bind_method(D_METHOD("get_id"), &AchievementState::get_id);
	ClassDB::bind_method(D_METHOD("is_unlocked"), &AchievementState::is_unlocked);
	ClassDB::bind_method(D_METHOD("get_unlock_time"), &AchievementState::get_unlock_time);
	ClassDB::bind_method(D_METHOD("get_unlock_unix_time"), &AchievementState::get_unlock_time);
	ClassDB::bind_method(D_METHOD("get_progress"), &AchievementState::get_progress);
	ClassDB::bind_method(D_METHOD("is_from_sync"), &AchievementState::is_from_sync);
	ClassDB::bind_method(D_METHOD("get_condition_count"), &AchievementState::get_condition_count);
	ClassDB::bind_method(D_METHOD("get_condition_progress", "index"), &AchievementState::get_condition_progress);

	ADD_PROPERTY(PropertyInfo(Variant::STRING_NAME, "id", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "", "get_id");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "unlocked", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "", "is_unlocked");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "unlock_time", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "", "get_unlock_time");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "unlock_unix_time", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "", "get_unlock_unix_time");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "progress", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "", "get_progress");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "from_sync", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "", "is_from_sync");
}
