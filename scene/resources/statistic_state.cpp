/**************************************************************************/
/*  statistic_state.cpp                                                   */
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

#include "statistic_state.h"

#include "core/object/class_db.h"

Ref<StatisticState> StatisticState::create(const StringName &p_id, const Variant &p_value, int64_t p_changed_time, bool p_from_sync) {
	Ref<StatisticState> state;
	state.instantiate();
	state->id = p_id;
	state->value = p_value;
	state->changed_time = p_changed_time;
	state->from_sync = p_from_sync;
	return state;
}

void StatisticState::_bind_methods() {
	ClassDB::bind_method(D_METHOD("get_id"), &StatisticState::get_id);
	ClassDB::bind_method(D_METHOD("get_value"), &StatisticState::get_value);
	ClassDB::bind_method(D_METHOD("get_changed_time"), &StatisticState::get_changed_time);
	ClassDB::bind_method(D_METHOD("get_changed_unix_time"), &StatisticState::get_changed_time);
	ClassDB::bind_method(D_METHOD("is_from_sync"), &StatisticState::is_from_sync);

	ADD_PROPERTY(PropertyInfo(Variant::STRING_NAME, "id", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "", "get_id");
	ADD_PROPERTY(PropertyInfo(Variant::NIL, "value", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NIL_IS_VARIANT), "", "get_value");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "changed_time", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "", "get_changed_time");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "changed_unix_time", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "", "get_changed_unix_time");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "from_sync", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "", "is_from_sync");
}
