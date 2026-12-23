/**************************************************************************/
/*  GodotDeviceNotificationStore.java                                     */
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

package org.godotengine.godot.notifications;

import android.content.Context;
import android.content.SharedPreferences;

/**
 * What the device notifications remember in the private settings of the app. The file is written with the first change,
 * never by reading.
 */
final class GodotDeviceNotificationStore {
	private static final String FILE_NAME = "godot_device_notifications";
	private static final String KEY_ASKED = "asked";

	private GodotDeviceNotificationStore() {}

	private static SharedPreferences getPreferences(Context context) {
		return context.getSharedPreferences(FILE_NAME, Context.MODE_PRIVATE);
	}

	/**
	 * Whether the player has answered the question of the system. Android itself does not tell "not asked yet" from "no".
	 */
	static boolean isAsked(Context context) {
		return getPreferences(context).getBoolean(KEY_ASKED, false);
	}

	static void setAsked(Context context) {
		getPreferences(context).edit().putBoolean(KEY_ASKED, true).apply();
	}
}
