/**************************************************************************/
/*  device_notifications_apple_embedded.mm                                */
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

#import "device_notifications_apple_embedded.h"

#include "core/os/os.h"

#import <UIKit/UIKit.h>

// Marks our messages: a plugin may have its own.
static NSString *const kThreadIdentifier = @"godot_device_notifications";
static NSString *const kUnixTimeKey = @"godot_unix_time";

static NSString *to_ns_string(const String &p_text) {
	NSString *text = [NSString stringWithUTF8String:p_text.utf8().get_data()];
	return text ? text : @"";
}

static bool erase_notification(LocalVector<DeviceNotification> &r_list, const String &p_id) {
	for (uint32_t i = 0; i < r_list.size(); i++) {
		if (r_list[i].id == p_id) {
			r_list.remove_at(i);
			return true;
		}
	}
	return false;
}

@implementation GDTDeviceNotifications

+ (GDTDeviceNotifications *)sharedInstance {
	static GDTDeviceNotifications *instance = nil;
	static dispatch_once_t once;
	dispatch_once(&once, ^{
		instance = [[GDTDeviceNotifications alloc] init];
	});
	return instance;
}

- (instancetype)init {
	self = [super init];
	if (self) {
		scheduled_changes = 0;
		permission = DeviceNotificationServer::PERMISSION_STATE_NOT_ASKED;

		UNUserNotificationCenter *center = [UNUserNotificationCenter currentNotificationCenter];
		if (center.delegate == nil) {
			center.delegate = self;
		}
		[[NSNotificationCenter defaultCenter]
				addObserver:self
				   selector:@selector(onApplicationDidBecomeActive:)
					   name:UIApplicationDidBecomeActiveNotification
					 object:nil];
		[self refreshPermissionState];
		[self refreshScheduled];
	}
	return self;
}

- (void)onApplicationDidBecomeActive:(NSNotification *)notification {
	[self refreshPermissionState];
	[self refreshScheduled];
}

- (void)refreshPermissionState {
	[[UNUserNotificationCenter currentNotificationCenter] getNotificationSettingsWithCompletionHandler:^(UNNotificationSettings *settings) {
		MutexLock lock(self->mutex);
		switch (settings.authorizationStatus) {
			case UNAuthorizationStatusNotDetermined:
				self->permission = DeviceNotificationServer::PERMISSION_STATE_NOT_ASKED;
				break;
			case UNAuthorizationStatusDenied:
				self->permission = DeviceNotificationServer::PERMISSION_STATE_DENIED;
				break;
			default: // Also the quiet and the short permission: the message shows.
				self->permission = DeviceNotificationServer::PERMISSION_STATE_GRANTED;
				break;
		}
	}];
}

- (void)refreshScheduled {
	uint64_t asked_at = 0;
	{
		MutexLock lock(mutex);
		asked_at = scheduled_changes;
	}
	[[UNUserNotificationCenter currentNotificationCenter] getPendingNotificationRequestsWithCompletionHandler:^(NSArray<UNNotificationRequest *> *requests) {
		LocalVector<DeviceNotification> planned;
		for (UNNotificationRequest *request in requests) {
			NSNumber *unix_time = request.content.userInfo[kUnixTimeKey];
			if (![request.content.threadIdentifier isEqualToString:kThreadIdentifier] || ![unix_time isKindOfClass:[NSNumber class]]) {
				continue;
			}
			DeviceNotification notification;
			notification.id = String::utf8([request.identifier UTF8String]);
			notification.title = String::utf8([request.content.title UTF8String]);
			notification.text = String::utf8([request.content.body UTF8String]);
			notification.unix_time = [unix_time longLongValue];
			planned.push_back(notification);
		}
		{
			MutexLock lock(self->mutex);
			if (self->scheduled_changes == asked_at) {
				self->scheduled = planned;
				return;
			}
		}
		[self refreshScheduled]; // The game has changed the plan meanwhile.
	}];
}

// Gives the message to the system. Without a trigger it shows now. The same identifier replaces a shown or planned one.
- (void)add:(const DeviceNotification &)notification trigger:(UNNotificationTrigger *)trigger {
	UNMutableNotificationContent *content = [[UNMutableNotificationContent alloc] init];
	content.title = to_ns_string(notification.title);
	content.body = to_ns_string(notification.text);
	content.sound = [UNNotificationSound defaultSound];
	content.threadIdentifier = kThreadIdentifier;
	content.userInfo = @{ kUnixTimeKey : @(notification.unix_time) };

	UNNotificationRequest *request = [UNNotificationRequest requestWithIdentifier:to_ns_string(notification.id) content:content trigger:trigger];
	[[UNUserNotificationCenter currentNotificationCenter] addNotificationRequest:request
														   withCompletionHandler:^(NSError *error) {
															   if (error) {
																   NSLog(@"The system did not take the device notification \"%@\": %@", request.identifier, error.localizedDescription);
																   [self refreshScheduled];
															   }
														   }];
}

- (Error)show:(const DeviceNotification &)notification {
	{
		MutexLock lock(mutex);
		erase_notification(scheduled, notification.id);
		scheduled_changes++;
	}
	[self add:notification trigger:nil];
	return OK;
}

- (Error)schedule:(const DeviceNotification &)notification {
	{
		MutexLock lock(mutex);
		erase_notification(scheduled, notification.id);
		scheduled.push_back(notification);
		scheduled_changes++;
	}
	const NSTimeInterval delay = MAX(double(notification.unix_time) - OS::get_singleton()->get_unix_time(), 0.1);
	[self add:notification trigger:[UNTimeIntervalNotificationTrigger triggerWithTimeInterval:delay repeats:NO]];
	return OK;
}

- (bool)cancel:(const String &)identifier {
	bool planned = false;
	{
		MutexLock lock(mutex);
		const double now = OS::get_singleton()->get_unix_time();
		for (const DeviceNotification &notification : scheduled) {
			if (notification.id == identifier && double(notification.unix_time) > now) {
				planned = true;
			}
		}
		erase_notification(scheduled, identifier);
		scheduled_changes++;
	}
	NSArray<NSString *> *identifiers = @[ to_ns_string(identifier) ];
	UNUserNotificationCenter *center = [UNUserNotificationCenter currentNotificationCenter];
	[center removePendingNotificationRequestsWithIdentifiers:identifiers];
	[center removeDeliveredNotificationsWithIdentifiers:identifiers];
	return planned;
}

- (void)cancelAll {
	NSMutableArray<NSString *> *identifiers = [NSMutableArray array];
	{
		MutexLock lock(mutex);
		for (const DeviceNotification &notification : scheduled) {
			[identifiers addObject:to_ns_string(notification.id)];
		}
		scheduled.clear();
		scheduled_changes++;
	}
	UNUserNotificationCenter *center = [UNUserNotificationCenter currentNotificationCenter];
	[center removePendingNotificationRequestsWithIdentifiers:identifiers];

	NSDate *called_at = [NSDate date];
	[center getDeliveredNotificationsWithCompletionHandler:^(NSArray<UNNotification *> *notifications) {
		NSMutableArray<NSString *> *shown = [NSMutableArray array];
		for (UNNotification *notification in notifications) {
			// Not a message of a plugin, and not one that the game has shown after this call.
			if ([notification.request.content.threadIdentifier isEqualToString:kThreadIdentifier] && [notification.date compare:called_at] != NSOrderedDescending) {
				[shown addObject:notification.request.identifier];
			}
		}
		[[UNUserNotificationCenter currentNotificationCenter] removeDeliveredNotificationsWithIdentifiers:shown];
	}];
}

- (LocalVector<DeviceNotification>)getScheduled {
	MutexLock lock(mutex);
	return LocalVector<DeviceNotification>(scheduled);
}

- (DeviceNotificationServer::PermissionState)getPermissionState {
	MutexLock lock(mutex);
	return permission;
}

- (void)requestPermission {
	const UNAuthorizationOptions options = UNAuthorizationOptionAlert | UNAuthorizationOptionSound;
	[[UNUserNotificationCenter currentNotificationCenter] requestAuthorizationWithOptions:options
																		completionHandler:^(BOOL granted, NSError *error) {
																			{
																				MutexLock lock(self->mutex);
																				self->permission = granted ? DeviceNotificationServer::PERMISSION_STATE_GRANTED : DeviceNotificationServer::PERMISSION_STATE_DENIED;
																			}
																			DeviceNotificationServer *server = DeviceNotificationServer::get_singleton();
																			if (server) {
																				server->post_permission_answer(granted);
																			}
																		}];
}

- (void)reportEarlyTap {
	String identifier;
	{
		MutexLock lock(mutex);
		identifier = opened_id;
		opened_id = String();
	}
	if (!identifier.is_empty()) {
		DeviceNotificationServer::get_singleton()->post_notification_opened(identifier);
	}
}

// The game is open: the message shows as always.
- (void)userNotificationCenter:(UNUserNotificationCenter *)center willPresentNotification:(UNNotification *)notification withCompletionHandler:(void (^)(UNNotificationPresentationOptions options))completionHandler {
	if ([notification.request.content.threadIdentifier isEqualToString:kThreadIdentifier]) {
		completionHandler(UNNotificationPresentationOptionBanner | UNNotificationPresentationOptionList | UNNotificationPresentationOptionSound);
	} else {
		completionHandler(UNNotificationPresentationOptionNone);
	}
}

- (void)userNotificationCenter:(UNUserNotificationCenter *)center didReceiveNotificationResponse:(UNNotificationResponse *)response withCompletionHandler:(void (^)(void))completionHandler {
	UNNotificationRequest *request = response.notification.request;
	if ([request.content.threadIdentifier isEqualToString:kThreadIdentifier] && [response.actionIdentifier isEqualToString:UNNotificationDefaultActionIdentifier]) {
		const String identifier = String::utf8([request.identifier UTF8String]);
		DeviceNotificationServer *server = DeviceNotificationServer::get_singleton();
		if (server) {
			server->post_notification_opened(identifier);
		} else {
			MutexLock lock(mutex);
			opened_id = identifier;
		}
	}
	completionHandler();
}

@end
