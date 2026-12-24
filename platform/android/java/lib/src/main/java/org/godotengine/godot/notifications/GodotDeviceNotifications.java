/**************************************************************************/
/*  GodotDeviceNotifications.java                                         */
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

import org.godotengine.godot.Godot;
import org.godotengine.godot.GodotLib;
import org.godotengine.godot.R;

import android.Manifest;
import android.app.Activity;
import android.app.AlarmManager;
import android.app.Notification;
import android.app.NotificationChannel;
import android.app.NotificationManager;
import android.app.PendingIntent;
import android.content.ComponentName;
import android.content.Context;
import android.content.Intent;
import android.content.pm.PackageInfo;
import android.content.pm.PackageManager;
import android.net.Uri;
import android.os.Build;
import android.service.notification.StatusBarNotification;
import android.util.Log;

import androidx.annotation.Keep;

import java.util.Arrays;
import java.util.Map;
import java.util.UUID;

/**
 * Shows the messages of `DeviceNotificationServer` through the {@link NotificationManager}, plans them with the
 * {@link AlarmManager}, asks the player for the permission and reports the tap.
 * <p>
 * Nothing is created before the first call: no channel, no file, no question.
 */
@Keep
public class GodotDeviceNotifications {
	private static final String TAG = GodotDeviceNotifications.class.getSimpleName();

	private static final String CHANNEL_ID = "godot_device_notifications";
	private static final String TAG_PREFIX = "godot_device_notifications/";
	static final String EXTRA_ID = "godot_device_notification_id";
	private static final String EXTRA_TAP = "godot_device_notification_tap"; // Another one each time a message shows.
	private static final int REQUEST_POST_NOTIFICATIONS_CODE = 1003;

	// Note: These constants must be in sync with DeviceNotificationServer::PermissionState from "servers/device_notification/device_notification_server.h".
	private static final int PERMISSION_STATE_NOT_ASKED = 0;
	private static final int PERMISSION_STATE_GRANTED = 1;
	private static final int PERMISSION_STATE_DENIED = 2;

	private final Context context;
	private final Godot godot;

	private final Object openedLock = new Object();
	private boolean engineReady = false;
	private String openedId = null; // A tap from before the engine was ready.

	public GodotDeviceNotifications(Context context, Godot godot) {
		this.context = context;
		this.godot = godot;
	}

	private static NotificationManager getManager(Context context) {
		return (NotificationManager)context.getSystemService(Context.NOTIFICATION_SERVICE);
	}

	/**
	 * Whether the player lets the messages through, for the app and for their channel.
	 */
	private static boolean isEnabled(Context context) {
		final NotificationManager manager = getManager(context);
		if (manager == null || !manager.areNotificationsEnabled()) {
			return false;
		}
		if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.O) {
			final NotificationChannel channel = manager.getNotificationChannel(CHANNEL_ID);
			return channel == null || channel.getImportance() != NotificationManager.IMPORTANCE_NONE;
		}
		return true;
	}

	/**
	 * Shows a message, also without a running engine.
	 */
	static boolean show(Context context, String id, String title, String text) {
		final NotificationManager manager = getManager(context);
		if (manager == null) {
			return false;
		}

		final Notification.Builder builder;
		if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.O) {
			final CharSequence label = context.getApplicationInfo().loadLabel(context.getPackageManager());
			manager.createNotificationChannel(new NotificationChannel(CHANNEL_ID, label, NotificationManager.IMPORTANCE_DEFAULT));
			builder = new Notification.Builder(context, CHANNEL_ID);
		} else {
			builder = new Notification.Builder(context);
		}
		builder.setSmallIcon(R.mipmap.icon_monochrome)
				.setContentTitle(title)
				.setAutoCancel(true)
				.setShowWhen(true);
		if (!text.isEmpty()) {
			builder.setContentText(text).setStyle(new Notification.BigTextStyle().bigText(text));
		}

		final Intent intent = context.getPackageManager().getLaunchIntentForPackage(context.getPackageName());
		if (intent != null) {
			intent.putExtra(EXTRA_ID, id);
			intent.putExtra(EXTRA_TAP, UUID.randomUUID().toString());
			// Two names can have the same hash, and Android does not compare the extras.
			if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.Q) {
				intent.setIdentifier(id);
			} else {
				intent.addCategory(TAG_PREFIX + id);
			}
			builder.setContentIntent(PendingIntent.getActivity(context, id.hashCode(), intent, PendingIntent.FLAG_UPDATE_CURRENT | PendingIntent.FLAG_IMMUTABLE));
		}

		manager.notify(TAG_PREFIX + id, id.hashCode(), builder.build());
		return true;
	}

	/**
	 * The alarm of a planned message. The name stands in the data too, so that every message has an alarm of its own.
	 */
	private static PendingIntent getAlarm(Context context, String id) {
		final Intent intent = new Intent(context, GodotDeviceNotificationReceiver.class)
									  .setAction(GodotDeviceNotificationReceiver.ACTION_SHOW)
									  .setData(Uri.fromParts("godot-device-notification", id, null))
									  .putExtra(EXTRA_ID, id);
		return PendingIntent.getBroadcast(context, id.hashCode(), intent, PendingIntent.FLAG_UPDATE_CURRENT | PendingIntent.FLAG_IMMUTABLE);
	}

	/**
	 * Not exact: that needs no extra permission, but Android may be up to an hour late.
	 */
	private static void setAlarm(Context context, String id, long unixTime) {
		final AlarmManager manager = (AlarmManager)context.getSystemService(Context.ALARM_SERVICE);
		manager.setAndAllowWhileIdle(AlarmManager.RTC_WAKEUP, unixTime * 1000, getAlarm(context, id));
	}

	private static void cancelAlarm(Context context, String id) {
		final AlarmManager manager = (AlarmManager)context.getSystemService(Context.ALARM_SERVICE);
		manager.cancel(getAlarm(context, id));
	}

	/**
	 * A game without planned messages has no receiver: nothing of it starts in the background.
	 */
	private static void setReceiverEnabled(Context context, boolean enabled) {
		final ComponentName receiver = new ComponentName(context, GodotDeviceNotificationReceiver.class);
		final int state = enabled ? PackageManager.COMPONENT_ENABLED_STATE_ENABLED : PackageManager.COMPONENT_ENABLED_STATE_DEFAULT;
		if (context.getPackageManager().getComponentEnabledSetting(receiver) != state) {
			context.getPackageManager().setComponentEnabledSetting(receiver, state, PackageManager.DONT_KILL_APP);
		}
	}

	/**
	 * Takes a message out of the plan. Returns true if it was planned.
	 */
	private static boolean removePlanned(Context context, String id) {
		synchronized (GodotDeviceNotificationStore.class) {
			final Map<String, GodotDeviceNotificationStore.Message> messages = GodotDeviceNotificationStore.getScheduled(context);
			if (messages.remove(id) == null) {
				return false;
			}
			cancelAlarm(context, id);
			GodotDeviceNotificationStore.setScheduled(context, messages);
			if (messages.isEmpty()) {
				setReceiverEnabled(context, false);
			}
			return true;
		}
	}

	/**
	 * Called by the receiver when the alarm of a message comes.
	 */
	static void showPlanned(Context context, String id) {
		synchronized (GodotDeviceNotificationStore.class) {
			final GodotDeviceNotificationStore.Message message = GodotDeviceNotificationStore.getScheduled(context).get(id);
			if (message == null) {
				return; // Taken back.
			}
			if (message.unixTime * 1000 > System.currentTimeMillis()) {
				setAlarm(context, id, message.unixTime); // The clock was set back: never early.
				return;
			}
			removePlanned(context, id);
			show(context, id, message.title, message.text);
		}
	}

	/**
	 * Sets the alarms again. A message whose time has passed shows at once.
	 */
	static void restorePlanned(Context context) {
		synchronized (GodotDeviceNotificationStore.class) {
			final Map<String, GodotDeviceNotificationStore.Message> messages = GodotDeviceNotificationStore.getScheduled(context);
			if (messages.isEmpty()) {
				return;
			}
			setReceiverEnabled(context, true);
			for (Map.Entry<String, GodotDeviceNotificationStore.Message> entry : messages.entrySet()) {
				if (entry.getValue().unixTime * 1000 > System.currentTimeMillis()) {
					setAlarm(context, entry.getKey(), entry.getValue().unixTime);
				} else {
					showPlanned(context, entry.getKey());
				}
			}
		}
	}

	/**
	 * Called by the engine on the render thread, as all public methods without another note.
	 */
	public boolean show(String id, String title, String text) {
		synchronized (GodotDeviceNotificationStore.class) { // Else the alarm of the planned one could come in between and replace this one.
			if (!show(context, id, title, text)) {
				return false;
			}
			removePlanned(context, id);
			return true;
		}
	}

	/**
	 * Plans a message, also for the time when the game is closed.
	 * @param unixTime Seconds since 1970, in UTC
	 */
	public boolean schedule(String id, String title, String text, long unixTime) {
		synchronized (GodotDeviceNotificationStore.class) {
			final Map<String, GodotDeviceNotificationStore.Message> messages = GodotDeviceNotificationStore.getScheduled(context);
			messages.put(id, new GodotDeviceNotificationStore.Message(title, text, unixTime));
			try {
				setAlarm(context, id, unixTime);
			} catch (IllegalStateException e) {
				Log.e(TAG, "Android takes no more alarms of this app", e);
				return false;
			}
			setReceiverEnabled(context, true);
			return GodotDeviceNotificationStore.setScheduled(context, messages);
		}
	}

	/**
	 * Returns the planned messages, four texts each: name, title, text, time.
	 */
	public String[] getScheduled() {
		final Map<String, GodotDeviceNotificationStore.Message> messages = GodotDeviceNotificationStore.getScheduled(context);
		final String[] result = new String[messages.size() * 4];
		int i = 0;
		for (Map.Entry<String, GodotDeviceNotificationStore.Message> entry : messages.entrySet()) {
			result[i++] = entry.getKey();
			result[i++] = entry.getValue().title;
			result[i++] = entry.getValue().text;
			result[i++] = Long.toString(entry.getValue().unixTime);
		}
		return result;
	}

	/**
	 * Takes a planned message back and removes it if it is still shown. Returns true if it was planned.
	 */
	public boolean cancel(String id) {
		final boolean planned = removePlanned(context, id);
		final NotificationManager manager = getManager(context);
		if (manager != null) {
			manager.cancel(TAG_PREFIX + id, id.hashCode());
		}
		return planned;
	}

	/**
	 * Takes all planned messages back and removes the ones that are still shown, not the ones of a plugin.
	 */
	public void cancelAll() {
		for (String id : GodotDeviceNotificationStore.getScheduled(context).keySet()) {
			removePlanned(context, id);
		}
		final NotificationManager manager = getManager(context);
		if (manager == null) {
			return;
		}
		for (StatusBarNotification notification : manager.getActiveNotifications()) {
			final String tag = notification.getTag();
			if (tag != null && tag.startsWith(TAG_PREFIX)) {
				manager.cancel(tag, notification.getId());
			}
		}
	}

	public int getPermissionState() {
		if (isEnabled(context)) {
			return PERMISSION_STATE_GRANTED;
		}
		if (canAsk() && context.checkSelfPermission(Manifest.permission.POST_NOTIFICATIONS) != PackageManager.PERMISSION_GRANTED && !GodotDeviceNotificationStore.isAsked(context)) {
			return PERMISSION_STATE_NOT_ASKED;
		}
		return PERMISSION_STATE_DENIED;
	}

	/**
	 * Whether this Android has a question for the player.
	 */
	private boolean canAsk() {
		return Build.VERSION.SDK_INT >= Build.VERSION_CODES.TIRAMISU;
	}

	private boolean isPermissionInManifest() {
		try {
			final PackageInfo info = context.getPackageManager().getPackageInfo(context.getPackageName(), PackageManager.GET_PERMISSIONS);
			return info.requestedPermissions != null && Arrays.asList(info.requestedPermissions).contains(Manifest.permission.POST_NOTIFICATIONS);
		} catch (PackageManager.NameNotFoundException e) {
			return false;
		}
	}

	/**
	 * Asks the player when the system has a question for it. The answer always comes, through
	 * {@link GodotLib#deviceNotificationPermissionAnswered(boolean)}.
	 */
	public void requestPermission() {
		if (isEnabled(context)) {
			answerPermission(true);
			return;
		}
		if (!canAsk() || context.checkSelfPermission(Manifest.permission.POST_NOTIFICATIONS) == PackageManager.PERMISSION_GRANTED) {
			answerPermission(false); // Switched off in the settings of the phone: there is no question for that.
			return;
		}
		if (!isPermissionInManifest()) {
			Log.e(TAG, "Tick \"Post Notifications\" in the Android export. The player cannot be asked.");
			answerPermission(false);
			return;
		}
		final Activity activity = godot.getActivity();
		if (activity == null) {
			answerPermission(false);
			return;
		}
		activity.runOnUiThread(() -> activity.requestPermissions(new String[] { Manifest.permission.POST_NOTIFICATIONS }, REQUEST_POST_NOTIFICATIONS_CODE));
	}

	private void answerPermission(boolean granted) {
		godot.runOnRenderThread(() -> GodotLib.deviceNotificationPermissionAnswered(granted));
	}

	/**
	 * Called on the UI thread with the answer of every permission dialog, also the one of `OS.request_permission()`.
	 */
	public void onRequestPermissionsResult(int requestCode, String[] permissions, int[] grantResults) {
		for (int i = 0; i < permissions.length; i++) {
			if (Manifest.permission.POST_NOTIFICATIONS.equals(permissions[i])) {
				GodotDeviceNotificationStore.setAsked(context);
				answerPermission(grantResults[i] == PackageManager.PERMISSION_GRANTED);
				return;
			}
		}
		if (requestCode == REQUEST_POST_NOTIFICATIONS_CODE) {
			answerPermission(false); // The dialog was not shown or closed without an answer.
		}
	}

	/**
	 * Called on the UI thread when the game comes to the front, with the intent that brought it there.
	 */
	public void onResume(Intent intent) {
		if (intent == null || (intent.getFlags() & Intent.FLAG_ACTIVITY_LAUNCHED_FROM_HISTORY) != 0) {
			return; // From the list of recent apps, the intent is an old one.
		}
		final String id = intent.getStringExtra(EXTRA_ID);
		if (id == null) {
			return;
		}
		intent.removeExtra(EXTRA_ID); // Each tap counts once.
		final String tap = intent.getStringExtra(EXTRA_TAP);
		if (tap != null && !GodotDeviceNotificationStore.addTap(context, tap)) {
			return; // Android has built the activity again, with its old intent.
		}

		synchronized (openedLock) {
			if (!engineReady) {
				openedId = id;
				return;
			}
		}
		godot.runOnRenderThread(() -> GodotLib.deviceNotificationOpened(id));
	}

	/**
	 * Called when the servers of the engine exist and the main scene does not run yet.
	 */
	public void onGodotSetupCompleted() {
		final String id;
		synchronized (openedLock) {
			engineReady = true;
			id = openedId;
			openedId = null;
		}
		if (id != null) {
			GodotLib.deviceNotificationOpened(id);
		}
		restorePlanned(context);
	}
}
