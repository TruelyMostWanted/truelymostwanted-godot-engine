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
import android.util.Log;

import org.json.JSONException;
import org.json.JSONObject;

import java.io.File;
import java.io.IOException;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.Iterator;
import java.util.LinkedHashMap;
import java.util.List;
import java.util.Map;

/**
 * What the device notifications remember in the private settings of the app. The file is written with the first change,
 * never by reading.
 * <p>
 * The game and the receiver of the alarms share one process. Whoever changes the plan holds the lock of this class.
 */
final class GodotDeviceNotificationStore {
	private static final String TAG = GodotDeviceNotificationStore.class.getSimpleName();

	private static final String FILE_NAME = "godot_device_notifications";
	private static final String KEY_SCHEDULED = "scheduled";
	private static final String KEY_TAPS = "taps";
	private static final int MAX_TAPS = 64;
	private static final String ASKED_FILE_NAME = "godot_device_notifications_asked";

	/**
	 * A planned message. The time is in seconds since 1970, in UTC.
	 */
	static final class Message {
		final String title;
		final String text;
		final long unixTime;

		Message(String title, String text, long unixTime) {
			this.title = title;
			this.text = text;
			this.unixTime = unixTime;
		}
	}

	private GodotDeviceNotificationStore() {}

	private static SharedPreferences getPreferences(Context context) {
		return context.getSharedPreferences(FILE_NAME, Context.MODE_PRIVATE);
	}

	/**
	 * Whether the player has answered the question of the system. Android itself does not tell "not asked yet" from "no".
	 * An empty file outside of the backup: on a new phone nobody was asked yet.
	 */
	private static File getAskedFile(Context context) {
		return new File(context.getNoBackupFilesDir(), ASKED_FILE_NAME);
	}

	static boolean isAsked(Context context) {
		return getAskedFile(context).exists();
	}

	static void setAsked(Context context) {
		try {
			getAskedFile(context).createNewFile();
		} catch (IOException e) {
			Log.e(TAG, "Unable to save that the player was asked", e);
		}
	}

	/**
	 * Remembers a tap, also for the next process of the game. Returns false if it is known already.
	 */
	static synchronized boolean addTap(Context context, String tap) {
		final String saved = getPreferences(context).getString(KEY_TAPS, "");
		final List<String> taps = new ArrayList<>(Arrays.asList(saved.split(",")));
		if (taps.contains(tap)) {
			return false;
		}
		taps.add(tap);
		final List<String> last = taps.subList(Math.max(0, taps.size() - MAX_TAPS), taps.size());
		getPreferences(context).edit().putString(KEY_TAPS, String.join(",", last)).apply();
		return true;
	}

	/**
	 * The planned messages by their name. A broken entry is dropped, the others stay.
	 */
	static synchronized Map<String, Message> getScheduled(Context context) {
		final Map<String, Message> messages = new LinkedHashMap<>();
		final String saved = getPreferences(context).getString(KEY_SCHEDULED, "");
		if (saved.isEmpty()) {
			return messages;
		}
		try {
			final JSONObject entries = new JSONObject(saved);
			for (Iterator<String> ids = entries.keys(); ids.hasNext();) {
				final String id = ids.next();
				try {
					final JSONObject entry = entries.getJSONObject(id);
					messages.put(id, new Message(entry.getString("title"), entry.optString("text"), entry.getLong("unix_time")));
				} catch (JSONException e) {
					Log.w(TAG, "Dropped the broken planned message " + id, e);
				}
			}
		} catch (JSONException e) {
			Log.w(TAG, "Dropped the broken list of planned messages", e);
		}
		return messages;
	}

	/**
	 * Written at once: the game may be closed right after it.
	 */
	static synchronized boolean setScheduled(Context context, Map<String, Message> messages) {
		final SharedPreferences.Editor editor = getPreferences(context).edit();
		if (messages.isEmpty()) {
			return editor.remove(KEY_SCHEDULED).commit();
		}
		final JSONObject entries = new JSONObject();
		try {
			for (Map.Entry<String, Message> message : messages.entrySet()) {
				final JSONObject entry = new JSONObject();
				entry.put("title", message.getValue().title);
				entry.put("text", message.getValue().text);
				entry.put("unix_time", message.getValue().unixTime);
				entries.put(message.getKey(), entry);
			}
		} catch (JSONException e) {
			Log.e(TAG, "Unable to save the planned messages", e);
			return false;
		}
		return editor.putString(KEY_SCHEDULED, entries.toString()).commit();
	}
}
