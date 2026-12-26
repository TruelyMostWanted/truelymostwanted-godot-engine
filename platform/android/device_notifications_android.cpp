/**************************************************************************/
/*  device_notifications_android.cpp                                      */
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

#include "device_notifications_android.h"

#include "thread_jandroid.h"

jobject DeviceNotificationsAndroid::notifications = nullptr;
jclass DeviceNotificationsAndroid::cls = nullptr;

jmethodID DeviceNotificationsAndroid::_show = nullptr;
jmethodID DeviceNotificationsAndroid::_schedule = nullptr;
jmethodID DeviceNotificationsAndroid::_cancel = nullptr;
jmethodID DeviceNotificationsAndroid::_cancel_all = nullptr;
jmethodID DeviceNotificationsAndroid::_get_scheduled = nullptr;
jmethodID DeviceNotificationsAndroid::_get_permission_state = nullptr;
jmethodID DeviceNotificationsAndroid::_request_permission = nullptr;

jstring DeviceNotificationsAndroid::_to_java(JNIEnv *p_env, const String &p_text) {
	const Char16String text = p_text.utf16();
	return p_env->NewString(reinterpret_cast<const jchar *>(text.get_data()), text.length());
}

String DeviceNotificationsAndroid::_from_java(JNIEnv *p_env, jstring p_text) {
	if (p_text == nullptr) {
		return String();
	}
	const jchar *text = p_env->GetStringChars(p_text, nullptr);
	if (text == nullptr) {
		return String();
	}
	const String result = String::utf16(reinterpret_cast<const char16_t *>(text), p_env->GetStringLength(p_text));
	p_env->ReleaseStringChars(p_text, text);
	return result;
}

// Returns true if the last call into Java has thrown. The exception goes into the log.
bool DeviceNotificationsAndroid::_check_exception(JNIEnv *p_env) {
	if (!p_env->ExceptionCheck()) {
		return false;
	}
	p_env->ExceptionDescribe();
	p_env->ExceptionClear();
	return true;
}

void DeviceNotificationsAndroid::setup(jobject p_notifications) {
	JNIEnv *env = get_jni_env();
	ERR_FAIL_NULL(env);
	ERR_FAIL_NULL(p_notifications);

	notifications = env->NewGlobalRef(p_notifications);
	jclass local_class = env->GetObjectClass(notifications);
	cls = (jclass)env->NewGlobalRef(local_class);
	env->DeleteLocalRef(local_class);

	_show = env->GetMethodID(cls, "show", "(Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;)Z");
	_schedule = env->GetMethodID(cls, "schedule", "(Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;J)Z");
	_cancel = env->GetMethodID(cls, "cancel", "(Ljava/lang/String;)Z");
	_cancel_all = env->GetMethodID(cls, "cancelAll", "()V");
	_get_scheduled = env->GetMethodID(cls, "getScheduled", "()[Ljava/lang/String;");
	_get_permission_state = env->GetMethodID(cls, "getPermissionState", "()I");
	_request_permission = env->GetMethodID(cls, "requestPermission", "()V");
}

void DeviceNotificationsAndroid::terminate() {
	JNIEnv *env = get_jni_env();
	ERR_FAIL_NULL(env);

	if (cls) {
		env->DeleteGlobalRef(cls);
		cls = nullptr;
	}
	if (notifications) {
		env->DeleteGlobalRef(notifications);
		notifications = nullptr;
	}
}

void DeviceNotificationsAndroid::java_opened(JNIEnv *p_env, jstring p_id) {
	if (DeviceNotificationServer::get_singleton()) {
		DeviceNotificationServer::get_singleton()->post_notification_opened(_from_java(p_env, p_id));
	}
}

void DeviceNotificationsAndroid::java_permission_answered(bool p_granted) {
	if (DeviceNotificationServer::get_singleton()) {
		DeviceNotificationServer::get_singleton()->post_permission_answer(p_granted);
	}
}

bool DeviceNotificationsAndroid::is_supported() {
	return notifications != nullptr;
}

Error DeviceNotificationsAndroid::show(const DeviceNotification &p_notification) {
	JNIEnv *env = get_jni_env();
	ERR_FAIL_NULL_V(env, ERR_UNAVAILABLE);

	jstring id = _to_java(env, p_notification.id);
	jstring title = _to_java(env, p_notification.title);
	jstring text = _to_java(env, p_notification.text);
	const bool done = env->CallBooleanMethod(notifications, _show, id, title, text);
	const bool failed = _check_exception(env);
	env->DeleteLocalRef(id);
	env->DeleteLocalRef(title);
	env->DeleteLocalRef(text);
	return done && !failed ? OK : ERR_UNAVAILABLE;
}

Error DeviceNotificationsAndroid::schedule(const DeviceNotification &p_notification) {
	JNIEnv *env = get_jni_env();
	ERR_FAIL_NULL_V(env, ERR_UNAVAILABLE);

	jstring id = _to_java(env, p_notification.id);
	jstring title = _to_java(env, p_notification.title);
	jstring text = _to_java(env, p_notification.text);
	const bool done = env->CallBooleanMethod(notifications, _schedule, id, title, text, (jlong)p_notification.unix_time);
	const bool failed = _check_exception(env);
	env->DeleteLocalRef(id);
	env->DeleteLocalRef(title);
	env->DeleteLocalRef(text);
	return done && !failed ? OK : ERR_UNAVAILABLE;
}

bool DeviceNotificationsAndroid::cancel(const String &p_id) {
	JNIEnv *env = get_jni_env();
	ERR_FAIL_NULL_V(env, false);

	jstring id = _to_java(env, p_id);
	const bool planned = env->CallBooleanMethod(notifications, _cancel, id);
	const bool failed = _check_exception(env);
	env->DeleteLocalRef(id);
	return planned && !failed;
}

void DeviceNotificationsAndroid::cancel_all() {
	JNIEnv *env = get_jni_env();
	ERR_FAIL_NULL(env);
	env->CallVoidMethod(notifications, _cancel_all);
	_check_exception(env);
}

LocalVector<DeviceNotification> DeviceNotificationsAndroid::get_scheduled() {
	LocalVector<DeviceNotification> result;
	JNIEnv *env = get_jni_env();
	ERR_FAIL_NULL_V(env, result);

	jobjectArray texts = (jobjectArray)env->CallObjectMethod(notifications, _get_scheduled);
	if (_check_exception(env) || texts == nullptr) {
		return result;
	}
	// Four texts per message: name, title, text, time.
	String parts[4];
	const jsize count = env->GetArrayLength(texts);
	for (jsize i = 0; i < count; i++) {
		jstring text = (jstring)env->GetObjectArrayElement(texts, i);
		parts[i % 4] = _from_java(env, text);
		env->DeleteLocalRef(text);
		if (i % 4 == 3) {
			DeviceNotification notification;
			notification.id = parts[0];
			notification.title = parts[1];
			notification.text = parts[2];
			notification.unix_time = parts[3].to_int();
			result.push_back(notification);
		}
	}
	env->DeleteLocalRef(texts);
	return result;
}

DeviceNotificationServer::PermissionState DeviceNotificationsAndroid::get_permission_state() {
	JNIEnv *env = get_jni_env();
	ERR_FAIL_NULL_V(env, DeviceNotificationServer::PERMISSION_STATE_DENIED);
	const jint state = env->CallIntMethod(notifications, _get_permission_state);
	return _check_exception(env) ? DeviceNotificationServer::PERMISSION_STATE_DENIED : DeviceNotificationServer::PermissionState(state);
}

void DeviceNotificationsAndroid::request_permission() {
	JNIEnv *env = get_jni_env();
	ERR_FAIL_NULL(env);
	env->CallVoidMethod(notifications, _request_permission);
	if (_check_exception(env)) {
		java_permission_answered(false); // The answer always comes.
	}
}
