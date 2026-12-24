/**************************************************************************/
/*  device_notifications_android.h                                        */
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

#include "servers/device_notification/device_notification_server.h"

#include <jni.h>

// The C++ side of GodotDeviceNotifications.java, for DisplayServerAndroid.
class DeviceNotificationsAndroid {
	static jobject notifications;
	static jclass cls;

	static jmethodID _show;
	static jmethodID _schedule;
	static jmethodID _cancel;
	static jmethodID _cancel_all;
	static jmethodID _get_scheduled;
	static jmethodID _get_permission_state;
	static jmethodID _request_permission;

	// Not NewStringUTF() and GetStringUTFChars(): they do not know characters outside of the BMP, such as emojis.
	static jstring _to_java(JNIEnv *p_env, const String &p_text);
	static String _from_java(JNIEnv *p_env, jstring p_text);
	static bool _check_exception(JNIEnv *p_env);

public:
	static void setup(jobject p_notifications);
	static void terminate();

	static void java_opened(JNIEnv *p_env, jstring p_id);
	static void java_permission_answered(bool p_granted);

	static bool is_supported();
	static Error show(const DeviceNotification &p_notification);
	static Error schedule(const DeviceNotification &p_notification);
	static bool cancel(const String &p_id);
	static void cancel_all();
	static LocalVector<DeviceNotification> get_scheduled();
	static DeviceNotificationServer::PermissionState get_permission_state();
	static void request_permission();
};
