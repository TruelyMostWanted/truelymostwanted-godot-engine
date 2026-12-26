/**************************************************************************/
/*  device_notifications_apple_embedded.h                                 */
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

#include "core/os/mutex.h"
#include "servers/device_notification/device_notification_server.h"

#import <UserNotifications/UserNotifications.h>

// Shows, plans and takes back the messages of DeviceNotificationServer through UNUserNotificationCenter and reports the tap.
// The system keeps the plan, also after a restart of the device. It answers later, on a thread of its own: this class keeps
// the last answer and asks again when the game comes to the front.
@interface GDTDeviceNotifications : NSObject <UNUserNotificationCenterDelegate> {
	BinaryMutex mutex; // Guards all of the following.
	LocalVector<DeviceNotification> scheduled;
	uint64_t scheduled_changes; // How often the game has changed the plan: an answer from before a change is too old.
	DeviceNotificationServer::PermissionState permission;
	String opened_id; // A tap from before the engine was ready.
	bool permission_known;
	bool scheduled_known;

	dispatch_group_t first_answers; // Empty when the system has told the permission and the plan once.
	bool waited_for_first_answers; // Main thread only.
}

// Created when the app has launched, before the first frame: else the tap that started the game is lost.
+ (GDTDeviceNotifications *)sharedInstance;

- (void)reportEarlyTap;

- (Error)show:(const DeviceNotification &)notification;
- (Error)schedule:(const DeviceNotification &)notification;
- (bool)cancel:(const String &)identifier;
- (void)cancelAll;
- (LocalVector<DeviceNotification>)getScheduled;
- (DeviceNotificationServer::PermissionState)getPermissionState;
- (void)requestPermission;

@end
