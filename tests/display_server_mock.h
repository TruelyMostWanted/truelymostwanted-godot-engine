/**************************************************************************/
/*  display_server_mock.h                                                 */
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

#include "servers/display/display_server_headless.h"

// Specialized DisplayServer for unittests based on DisplayServerHeadless, that
// additionally supports things like mouse enter/exit events and clipboard.
class DisplayServerMock : public DisplayServerHeadless {
	GDSOFTCLASS(DisplayServerMock, DisplayServerHeadless);

private:
	friend class DisplayServer;

	Vector2i max_window_size; // Zero: no limit.
	Rect2i screen_usable_rect; // Empty: no screen, as in the headless display server.
	DisplayServerEnums::WindowMode window_mode = DisplayServerEnums::WINDOW_MODE_WINDOWED;
	Point2i mouse_position = Point2i(-1, -1); // Outside of Window.
	DisplayServerEnums::CursorShape cursor_shape = DisplayServerEnums::CursorShape::CURSOR_ARROW;
	bool window_over = false;
	bool window_focused = true;
	Callable event_callback;

	String name = "mock";
	String clipboard_text;
	String primary_clipboard_text;

	bool text_to_speech = false;
	PackedStringArray spoken_texts;
	bool speech_interrupted = false;
	bool screen_reader_active = false;

	static Vector<String> get_rendering_drivers_func();
	static DisplayServer *create_func(const String &p_rendering_driver, DisplayServerEnums::WindowMode p_mode, DisplayServerEnums::VSyncMode p_vsync_mode, uint32_t p_flags, const Vector2i *p_position, const Vector2i &p_resolution, int p_screen, DisplayServerEnums::Context p_context, int64_t p_parent_window, Error &r_error);

	void _set_mouse_position(const Point2i &p_position);
	void _set_window_over(bool p_over);
	void _send_window_event(DisplayServerEnums::WindowEvent p_event);

public:
	bool has_feature(DisplayServerEnums::Feature p_feature) const override;

	String get_name() const override { return name; }
	void set_name(const String &p_name) { name = p_name; } // To test code that asks for the name, such as "headless".

	// You can simulate DisplayServer-events by calling this function.
	// The events will be delivered to Godot's Input-system.
	// Mouse-events (Button & Motion) will additionally update the DisplayServer's mouse position.
	// For Mouse motion events, the `relative`-property is set based on the distance to the previous mouse position.
	void simulate_event(Ref<InputEvent> p_event);

	// Returns the current cursor shape.
	DisplayServerEnums::CursorShape get_cursor_shape() {
		return cursor_shape;
	}

	virtual Point2i mouse_get_position() const override { return mouse_position; }

	virtual void clipboard_set(const String &p_text) override { clipboard_text = p_text; }
	virtual String clipboard_get() const override { return clipboard_text; }
	virtual void clipboard_set_primary(const String &p_text) override { primary_clipboard_text = p_text; }
	virtual String clipboard_get_primary() const override { return primary_clipboard_text; }

	virtual void window_set_size(const Size2i p_size, DisplayServerEnums::WindowID p_window = DisplayServerEnums::MAIN_WINDOW_ID) override {
		size = max_window_size == Vector2i() ? p_size : p_size.min(max_window_size);
	}

	// Simulates a display server that limits the size of its windows, like an OS clamping a window to the desktop.
	void set_max_window_size(const Size2i &p_size) { max_window_size = p_size; }

	virtual Rect2i screen_get_usable_rect(int p_screen = DisplayServerEnums::SCREEN_OF_MAIN_WINDOW) const override { return screen_usable_rect; }

	// Without a screen, every popup is cut to its minimum size.
	void set_screen_usable_rect(const Rect2i &p_rect) { screen_usable_rect = p_rect; }

	virtual DisplayServerEnums::WindowID create_sub_window(DisplayServerEnums::WindowMode p_mode, DisplayServerEnums::VSyncMode p_vsync_mode, uint32_t p_flags, const Rect2i &p_rect = Rect2i(), bool p_exclusive = false, DisplayServerEnums::WindowID p_transient_parent = DisplayServerEnums::INVALID_WINDOW_ID) override;

	// There is one mode for all windows. The event is also sent when the mode stays the same, like an OS does it.
	virtual void window_set_mode(DisplayServerEnums::WindowMode p_mode, DisplayServerEnums::WindowID p_window = DisplayServerEnums::MAIN_WINDOW_ID) override;
	virtual DisplayServerEnums::WindowMode window_get_mode(DisplayServerEnums::WindowID p_window = DisplayServerEnums::MAIN_WINDOW_ID) const override { return window_mode; }

	virtual bool can_any_window_draw() const override { return window_mode != DisplayServerEnums::WINDOW_MODE_MINIMIZED; }

	virtual bool window_is_focused(DisplayServerEnums::WindowID p_window = DisplayServerEnums::MAIN_WINDOW_ID) const override { return window_focused; }

	// Only the answer of window_is_focused(), no event is sent.
	void set_window_focused(bool p_focused) { window_focused = p_focused; }

	virtual void cursor_set_shape(DisplayServerEnums::CursorShape p_shape) override {
		cursor_shape = p_shape;
	}

	virtual void window_set_window_event_callback(const Callable &p_callable, DisplayServerEnums::WindowID p_window = DisplayServerEnums::MAIN_WINDOW_ID) override {
		event_callback = p_callable;
	}

	// Plays a device for DeviceNotificationServer: a phone, or a desktop that only shows. Without a mode, nothing is supported.
	enum NotificationDevice {
		NOTIFICATION_DEVICE_NONE,
		NOTIFICATION_DEVICE_DESKTOP,
		NOTIFICATION_DEVICE_PHONE,
	};
	NotificationDevice notification_device = NOTIFICATION_DEVICE_NONE;
	DeviceNotificationServer::PermissionState notification_permission = DeviceNotificationServer::PERMISSION_STATE_NOT_ASKED;
	int notification_questions = 0;
	LocalVector<DeviceNotification> phone_shown;
	LocalVector<DeviceNotification> phone_scheduled;

	struct DesktopToast {
		int number = 0;
		String title;
		String text;
		Callable callback;
	};
	LocalVector<DesktopToast> desktop_toasts; // The ones that are still shown.
	int next_toast_number = 0;

	// There is one display server per test case: each subcase starts with a new device.
	void reset_notification_device(NotificationDevice p_device) {
		notification_device = p_device;
		name = "mock";
		notification_permission = DeviceNotificationServer::PERMISSION_STATE_NOT_ASKED;
		notification_questions = 0;
		phone_shown.clear();
		phone_scheduled.clear();
		desktop_toasts.clear();
		next_toast_number = 0;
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

	virtual DisplayServerEnums::NotificationID send_toast_notification(const String &p_title, const String &p_text, const Ref<Texture2D> &p_image, const Callable &p_callback) override {
		if (notification_device != NOTIFICATION_DEVICE_DESKTOP) {
			return DisplayServerEnums::INVALID_NOTIFICATION_ID;
		}
		DesktopToast toast;
		toast.number = next_toast_number++;
		toast.title = p_title;
		toast.text = p_text;
		toast.callback = p_callback;
		desktop_toasts.push_back(toast);
		return toast.number;
	}
	virtual void hide_toast_notification(DisplayServerEnums::NotificationID p_id) override {
		for (uint32_t i = 0; i < desktop_toasts.size(); i++) {
			if (desktop_toasts[i].number == p_id) {
				desktop_toasts.remove_at(i);
				return;
			}
		}
	}

	virtual bool device_notification_is_supported() const override { return notification_device != NOTIFICATION_DEVICE_NONE; }
	virtual bool device_notification_is_scheduling_supported() const override { return notification_device == NOTIFICATION_DEVICE_PHONE; }
	virtual Error device_notification_show(const DeviceNotification &p_notification) override {
		erase_notification(phone_scheduled, p_notification.id);
		erase_notification(phone_shown, p_notification.id);
		phone_shown.push_back(p_notification);
		return OK;
	}
	virtual Error device_notification_schedule(const DeviceNotification &p_notification) override {
		erase_notification(phone_scheduled, p_notification.id);
		phone_scheduled.push_back(p_notification);
		return OK;
	}
	virtual bool device_notification_cancel(const String &p_id) override {
		erase_notification(phone_shown, p_id);
		return erase_notification(phone_scheduled, p_id);
	}
	virtual void device_notification_cancel_all() override {
		phone_shown.clear();
		phone_scheduled.clear();
	}
	virtual LocalVector<DeviceNotification> device_notification_get_scheduled() const override { return LocalVector<DeviceNotification>(phone_scheduled); }
	virtual DeviceNotificationServer::PermissionState device_notification_get_permission_state() const override { return notification_permission; }
	virtual void device_notification_request_permission() override { notification_questions++; }

	// Off at first, so that nothing is spoken. While it is on, the texts are only recorded.
	void set_text_to_speech(bool p_enabled) {
		text_to_speech = p_enabled;
		spoken_texts.clear();
		speech_interrupted = false;
	}
	PackedStringArray get_spoken_texts() const { return spoken_texts; }
	bool is_speech_interrupted() const { return speech_interrupted; }
	virtual void tts_speak(const String &p_text, const String &p_voice, int p_volume = 50, float p_pitch = 1.0f, float p_rate = 1.0f, int64_t p_utterance_id = 0, bool p_interrupt = false) override {
		spoken_texts.push_back(p_text);
		speech_interrupted = speech_interrupted || p_interrupt;
	}

	void set_screen_reader_active(bool p_active) { screen_reader_active = p_active; }
	virtual int accessibility_screen_reader_active() const override { return screen_reader_active ? 1 : 0; }

	static void register_mock_driver() {
		register_create_function("mock", create_func, get_rendering_drivers_func);
	}

	DisplayServerMock() {
		size = Size2i(1920, 1080);
	}
};

// Utility macros to send an event actions to a given object
// Requires Message Queue and InputMap to be setup.
// SEND_GUI_ACTION    - takes an input map key. e.g SEND_GUI_ACTION("ui_text_newline").
// SEND_GUI_KEY_EVENT - takes a keycode set.   e.g SEND_GUI_KEY_EVENT(Key::A | KeyModifierMask::META).
// SEND_GUI_KEY_UP_EVENT - takes a keycode set.   e.g SEND_GUI_KEY_UP_EVENT(Key::A | KeyModifierMask::META).
// SEND_GUI_MOUSE_BUTTON_EVENT - takes a position, mouse button, mouse mask and modifiers e.g SEND_GUI_MOUSE_BUTTON_EVENT(Vector2(50, 50), MOUSE_BUTTON_NONE, MOUSE_BUTTON_NONE, Key::None);
// SEND_GUI_MOUSE_BUTTON_RELEASED_EVENT - takes a position, mouse button, mouse mask and modifiers e.g SEND_GUI_MOUSE_BUTTON_RELEASED_EVENT(Vector2(50, 50), MOUSE_BUTTON_NONE, MOUSE_BUTTON_NONE, Key::None);
// SEND_GUI_MOUSE_MOTION_EVENT - takes a position, mouse mask and modifiers e.g SEND_GUI_MOUSE_MOTION_EVENT(Vector2(50, 50), MouseButtonMask::LEFT, KeyModifierMask::META);
// SEND_GUI_DOUBLE_CLICK - takes a position and modifiers. e.g SEND_GUI_DOUBLE_CLICK(Vector2(50, 50), KeyModifierMask::META);

#define _SEND_DISPLAYSERVER_EVENT(m_event) ((DisplayServerMock *)(DisplayServer::get_singleton()))->simulate_event(m_event);

#define SEND_GUI_ACTION(m_action) \
	{ \
		const List<Ref<InputEvent>> *events = InputMap::get_singleton()->action_get_events(m_action); \
		const List<Ref<InputEvent>>::Element *first_event = events->front(); \
		Ref<InputEventKey> event = first_event->get()->duplicate(); \
		event->set_pressed(true); \
		_SEND_DISPLAYSERVER_EVENT(event); \
		MessageQueue::get_singleton()->flush(); \
	}

#define SEND_GUI_KEY_EVENT(m_input) \
	{ \
		Ref<InputEventKey> event = InputEventKey::create_reference(m_input); \
		event->set_pressed(true); \
		_SEND_DISPLAYSERVER_EVENT(event); \
		MessageQueue::get_singleton()->flush(); \
	}

#define SEND_GUI_KEY_UP_EVENT(m_input) \
	{ \
		Ref<InputEventKey> event = InputEventKey::create_reference(m_input); \
		event->set_pressed(false); \
		_SEND_DISPLAYSERVER_EVENT(event); \
		MessageQueue::get_singleton()->flush(); \
	}

#define _UPDATE_EVENT_MODIFIERS(m_event, m_modifiers) \
	m_event->set_shift_pressed(((m_modifiers) & KeyModifierMask::SHIFT) != Key::NONE); \
	m_event->set_alt_pressed(((m_modifiers) & KeyModifierMask::ALT) != Key::NONE); \
	m_event->set_ctrl_pressed(((m_modifiers) & KeyModifierMask::CTRL) != Key::NONE); \
	m_event->set_meta_pressed(((m_modifiers) & KeyModifierMask::META) != Key::NONE);

#define _CREATE_GUI_MOUSE_EVENT(m_screen_pos, m_input, m_mask, m_modifiers) \
	Ref<InputEventMouseButton> event; \
	event.instantiate(); \
	event->set_position(m_screen_pos); \
	event->set_button_index(m_input); \
	event->set_button_mask(m_mask); \
	event->set_factor(1); \
	_UPDATE_EVENT_MODIFIERS(event, m_modifiers); \
	event->set_pressed(true);

#define _CREATE_GUI_TOUCH_EVENT(m_screen_pos, m_pressed, m_double) \
	Ref<InputEventScreenTouch> event; \
	event.instantiate(); \
	event->set_position(m_screen_pos); \
	event->set_pressed(m_pressed); \
	event->set_double_tap(m_double);

#define SEND_GUI_MOUSE_BUTTON_EVENT(m_screen_pos, m_input, m_mask, m_modifiers) \
	{ \
		_CREATE_GUI_MOUSE_EVENT(m_screen_pos, m_input, m_mask, m_modifiers); \
		_SEND_DISPLAYSERVER_EVENT(event); \
		MessageQueue::get_singleton()->flush(); \
	}

#define SEND_GUI_MOUSE_BUTTON_RELEASED_EVENT(m_screen_pos, m_input, m_mask, m_modifiers) \
	{ \
		_CREATE_GUI_MOUSE_EVENT(m_screen_pos, m_input, m_mask, m_modifiers); \
		event->set_pressed(false); \
		_SEND_DISPLAYSERVER_EVENT(event); \
		MessageQueue::get_singleton()->flush(); \
	}

#define SEND_GUI_DOUBLE_CLICK(m_screen_pos, m_modifiers) \
	{ \
		_CREATE_GUI_MOUSE_EVENT(m_screen_pos, MouseButton::LEFT, MouseButtonMask::NONE, m_modifiers); \
		event->set_double_click(true); \
		_SEND_DISPLAYSERVER_EVENT(event); \
		MessageQueue::get_singleton()->flush(); \
	}

// We toggle _print_error_enabled to prevent display server not supported warnings.
#define SEND_GUI_MOUSE_MOTION_EVENT(m_screen_pos, m_mask, m_modifiers) \
	{ \
		bool errors_enabled = CoreGlobals::print_error_enabled; \
		CoreGlobals::print_error_enabled = false; \
		Ref<InputEventMouseMotion> event; \
		event.instantiate(); \
		event->set_position(m_screen_pos); \
		event->set_button_mask(m_mask); \
		_UPDATE_EVENT_MODIFIERS(event, m_modifiers); \
		_SEND_DISPLAYSERVER_EVENT(event); \
		MessageQueue::get_singleton()->flush(); \
		CoreGlobals::print_error_enabled = errors_enabled; \
	}

#define SEND_GUI_TOUCH_EVENT(m_screen_pos, m_pressed, m_double) \
	{ \
		_CREATE_GUI_TOUCH_EVENT(m_screen_pos, m_pressed, m_double) \
		_SEND_DISPLAYSERVER_EVENT(event); \
		MessageQueue::get_singleton()->flush(); \
	}
