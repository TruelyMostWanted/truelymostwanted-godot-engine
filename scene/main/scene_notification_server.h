/**************************************************************************/
/*  scene_notification_server.h                                           */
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

#include "core/object/object.h"
#include "core/os/rw_lock.h"
#include "core/string/string_name.h"
#include "core/templates/a_hash_map.h"
#include "core/templates/local_vector.h"

// Gives each notification name its own number (#1116). A number is valid until the game ends.
// Every method can be called from any thread.
class SceneNotificationServer : public Object {
	GDCLASS(SceneNotificationServer, Object);

	static SceneNotificationServer *singleton;

	// The place of a name in `names` plus FIRST_NOTIFICATION is its number.
	struct SceneNotificationNames {
		LocalVector<StringName> names;
		AHashMap<StringName, int32_t> numbers;
	};

	SceneNotificationNames notification_names;
	mutable RWLock names_lock;

protected:
	static void _bind_methods();

public:
	static constexpr int FIRST_NOTIFICATION = 1000000000; // Godot's own numbers end at 10000.

	static SceneNotificationServer *get_singleton();

	int register_notification(const StringName &p_name);
	bool has_notification(const StringName &p_name) const;
	StringName get_notification_name(int p_notification) const;

	SceneNotificationServer();
	~SceneNotificationServer();
};
