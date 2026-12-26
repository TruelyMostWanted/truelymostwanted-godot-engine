/**************************************************************************/
/*  test_window.cpp                                                       */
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

#include "tests/test_macros.h"

TEST_FORCE_LINK(test_window)

#include "core/input/input_map.h" // IWYU pragma: keep // Used by `SEND_GUI_MOUSE_MOTION_EVENT` macro.
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "core/object/message_queue.h"
#include "scene/gui/control.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "tests/display_server_mock.h"

namespace TestWindow {

class NotificationControlWindow : public Control {
	GDCLASS(NotificationControlWindow, Control);

protected:
	void _notification(int p_what) {
		switch (p_what) {
			case NOTIFICATION_MOUSE_ENTER: {
				mouse_over = true;
			} break;

			case NOTIFICATION_MOUSE_EXIT: {
				mouse_over = false;
			} break;
		}
	}

public:
	bool mouse_over = false;
};

// Writes the mode signals of a window into one list, so that their order is visible.
class ModeSignalRecorder : public Object {
	GDCLASS(ModeSignalRecorder, Object);

	Vector<String> names;

	void _record(const String &p_name) { names.push_back(p_name); }

public:
	void watch(Window *p_window) {
		for (const char *name : { "minimized", "maximized", "restored" }) {
			p_window->connect(name, callable_mp(this, &ModeSignalRecorder::_record).bind(String(name)));
		}
	}

	void clear() {
		MessageQueue::get_singleton()->flush();
		names.clear();
	}

	// The signals since the last call, after all deferred calls.
	String take() {
		MessageQueue::get_singleton()->flush();
		const String taken = String(", ").join(names);
		names.clear();
		return taken;
	}

	bool is_empty() const { return names.is_empty(); }
};

// Can close its window as soon as the mouse enters it, or another one as soon as the mouse leaves. Counts `mouse_entered` of the window.
class MouseEnterCloser : public Control {
	GDCLASS(MouseEnterCloser, Control);

protected:
	void _notification(int p_what) {
		if (p_what == NOTIFICATION_WM_MOUSE_ENTER) {
			notifications++;
			if (closes_window) {
				get_window()->hide();
			}
		} else if (p_what == NOTIFICATION_WM_MOUSE_EXIT && closed_on_exit != nullptr) {
			closed_on_exit->hide();
		}
	}

public:
	bool closes_window = false;
	Window *closed_on_exit = nullptr;
	int notifications = 0;
	int signals = 0;

	void on_mouse_entered() { signals++; }
};

TEST_CASE("[SceneTree][Window]") {
	Window *root = SceneTree::get_singleton()->get_root();

	SUBCASE("Control-mouse-over within Window-black bars should not happen") {
		Window *w = memnew(Window);
		root->add_child(w);
		w->set_size(Size2i(400, 200));
		w->set_position(Size2i(0, 0));
		w->set_content_scale_size(Size2i(200, 200));
		w->set_content_scale_mode(Window::CONTENT_SCALE_MODE_CANVAS_ITEMS);
		w->set_content_scale_aspect(Window::CONTENT_SCALE_ASPECT_KEEP);
		NotificationControlWindow *c = memnew(NotificationControlWindow);
		w->add_child(c);
		c->set_size(Size2i(100, 100));
		c->set_position(Size2i(-50, -50));

		CHECK_FALSE(c->mouse_over);
		SEND_GUI_MOUSE_MOTION_EVENT(Point2i(110, 10), MouseButtonMask::NONE, Key::NONE);
		CHECK(c->mouse_over);
		SEND_GUI_MOUSE_MOTION_EVENT(Point2i(90, 10), MouseButtonMask::NONE, Key::NONE);
		CHECK_FALSE(c->mouse_over); // GH-80011

		/* TODO:
		SEND_GUI_MOUSE_BUTTON_EVENT(Point2i(90, 10), MouseButton::LEFT, MouseButtonMask::LEFT, Key::NONE);
		SEND_GUI_MOUSE_BUTTON_RELEASED_EVENT(Point2i(90, 10), MouseButton::LEFT, MouseButtonMask::NONE, Key::NONE);
		CHECK(Control was not pressed);
		*/

		memdelete(c);
		memdelete(w);
	}

	SUBCASE("Window keeps its requested size when the display server limits the native window") {
		// Regression (#264): taking the size back from the display server made popups keep an OS-clamped size.
		DisplayServerMock *ds = (DisplayServerMock *)(DisplayServer::get_singleton());
		const Size2i old_size = root->get_size();

		ds->set_max_window_size(Size2i(800, 600));
		root->set_size(Size2i(800, 900));
		CHECK(ds->window_get_size() == Size2i(800, 600));
		CHECK(root->get_size() == Size2i(800, 900));

		ds->set_max_window_size(Size2i());
		root->set_size(old_size);
		CHECK(root->get_size() == old_size);
		CHECK(ds->window_get_size() == old_size);
	}
}

TEST_CASE("[SceneTree][Window] Signals of a changed mode") {
	Window *root = SceneTree::get_singleton()->get_root();
	ModeSignalRecorder recorder;
	recorder.watch(root);

	// The subcases share the root window, each one starts windowed.
	root->set_mode(Window::MODE_WINDOWED);
	recorder.clear();

	SUBCASE("Any mode to minimized") {
		for (Window::Mode mode : { Window::MODE_WINDOWED, Window::MODE_MAXIMIZED, Window::MODE_FULLSCREEN, Window::MODE_EXCLUSIVE_FULLSCREEN }) {
			root->set_mode(mode);
			recorder.clear();
			root->set_mode(Window::MODE_MINIMIZED);
			CHECK(recorder.is_empty()); // Not inside the line that sets the mode.
			CHECK(recorder.take() == "minimized");
			CHECK(root->get_mode() == Window::MODE_MINIMIZED);
			CHECK_FALSE(DisplayServer::get_singleton()->can_any_window_draw());
		}
	}

	SUBCASE("Minimized to windowed or fullscreen") {
		for (Window::Mode mode : { Window::MODE_WINDOWED, Window::MODE_FULLSCREEN, Window::MODE_EXCLUSIVE_FULLSCREEN }) {
			root->set_mode(Window::MODE_MINIMIZED);
			recorder.clear();
			root->set_mode(mode);
			CHECK(recorder.take() == "restored");
			CHECK(DisplayServer::get_singleton()->can_any_window_draw());
		}
	}

	SUBCASE("Minimized to maximized") {
		root->set_mode(Window::MODE_MINIMIZED);
		recorder.clear();
		root->set_mode(Window::MODE_MAXIMIZED);
		CHECK(recorder.take() == "restored, maximized");
	}

	SUBCASE("Windowed or fullscreen to maximized") {
		root->set_mode(Window::MODE_MAXIMIZED);
		CHECK(recorder.take() == "maximized");
		root->set_mode(Window::MODE_FULLSCREEN);
		recorder.clear();
		root->set_mode(Window::MODE_MAXIMIZED);
		CHECK(recorder.take() == "maximized");
	}

	SUBCASE("Maximized or fullscreen to windowed") {
		for (Window::Mode mode : { Window::MODE_MAXIMIZED, Window::MODE_FULLSCREEN, Window::MODE_EXCLUSIVE_FULLSCREEN }) {
			root->set_mode(mode);
			recorder.clear();
			root->set_mode(Window::MODE_WINDOWED);
			CHECK(recorder.take() == "restored");
		}
	}

	SUBCASE("Windowed or maximized to fullscreen, and between the two kinds of fullscreen") {
		root->set_mode(Window::MODE_FULLSCREEN);
		CHECK(recorder.take() == "");
		root->set_mode(Window::MODE_EXCLUSIVE_FULLSCREEN);
		CHECK(recorder.take() == "");
		root->set_mode(Window::MODE_MAXIMIZED);
		recorder.clear();
		root->set_mode(Window::MODE_FULLSCREEN);
		CHECK(recorder.take() == "");
	}

	SUBCASE("The mode it already has") {
		for (Window::Mode mode : { Window::MODE_WINDOWED, Window::MODE_MAXIMIZED, Window::MODE_MINIMIZED }) {
			root->set_mode(mode);
			recorder.clear();
			root->set_mode(mode);
			CHECK(recorder.take() == "");
		}
	}

	SUBCASE("Minimized and back before the signals are sent") {
		root->set_mode(Window::MODE_MINIMIZED);
		root->set_mode(Window::MODE_WINDOWED);
		CHECK(recorder.take() == "");
	}
}

TEST_CASE("[SceneTree][Window] No mode signals when a window opens or hides") {
	Window *root = SceneTree::get_singleton()->get_root();
	root->set_embedding_subwindows(false);

	Window *w = memnew(Window);
	ModeSignalRecorder recorder;
	recorder.watch(w);
	w->set_mode(Window::MODE_MAXIMIZED);
	root->add_child(w);
	REQUIRE_FALSE(w->is_embedded());
	CHECK(recorder.take() == "");

	// The display server reports the mode the window was opened with.
	w->set_mode(Window::MODE_MAXIMIZED);
	CHECK(recorder.take() == "");

	w->set_mode(Window::MODE_MINIMIZED);
	w->hide();
	CHECK(recorder.take() == "");

	memdelete(w);
}

static MouseEnterCloser *add_window_with_closer(Window *p_root) {
	Window *w = memnew(Window);
	w->set_size(Size2i(200, 200));
	MouseEnterCloser *closer = memnew(MouseEnterCloser);
	w->add_child(closer);
	w->connect("mouse_entered", callable_mp(closer, &MouseEnterCloser::on_mouse_entered));
	p_root->add_child(w);
	return closer;
}

TEST_CASE("[SceneTree][Window] A window closed in NOTIFICATION_WM_MOUSE_ENTER is not the hovered window") {
	// The mock display server keeps the mouse position of the last subcase or test. Without a change, it reports no enter.
	SEND_GUI_MOUSE_MOTION_EVENT(Point2i(-10, -10), MouseButtonMask::NONE, Key::NONE);

	Window *root = SceneTree::get_singleton()->get_root();
	root->set_embedding_subwindows(false);
	MouseEnterCloser *closer = add_window_with_closer(root);
	Window *w = closer->get_window();
	REQUIRE_FALSE(w->is_embedded());

	int expected_signals = 0;
	SUBCASE("The window stays open") {
		expected_signals = 1;
	}
	SUBCASE("The window is closed") {
		closer->closes_window = true;
	}

	SEND_GUI_MOUSE_MOTION_EVENT(Point2i(10, 10), MouseButtonMask::NONE, Key::NONE);
	CHECK(closer->notifications == 1);
	CHECK(w->is_visible() != closer->closes_window);
	CHECK(closer->signals == expected_signals);

	// The root window passes the motion on to the hovered window.
	Ref<InputEventMouseMotion> motion;
	motion.instantiate();
	motion->set_position(Point2i(20, 20));
	root->push_input(motion);
	CHECK(closer->signals == expected_signals);

	w->hide(); // The mock display server gives every window the ID of the main window, which is not closed when it is freed.
	memdelete(w);
}

TEST_CASE("[SceneTree][Window] A window closed by the mouse exit of the last window is not the hovered window") {
	SEND_GUI_MOUSE_MOTION_EVENT(Point2i(-10, -10), MouseButtonMask::NONE, Key::NONE);

	Window *root = SceneTree::get_singleton()->get_root();
	root->set_embedding_subwindows(false);
	MouseEnterCloser *old_closer = add_window_with_closer(root);
	SEND_GUI_MOUSE_MOTION_EVENT(Point2i(10, 10), MouseButtonMask::NONE, Key::NONE);
	REQUIRE(old_closer->notifications == 1);

	// The mock display server sends its events to the window that was opened last. That one is gone, so the exit is lost.
	Window *lost = memnew(Window);
	root->add_child(lost);
	lost->hide();
	memdelete(lost);
	SEND_GUI_MOUSE_MOTION_EVENT(Point2i(-10, -10), MouseButtonMask::NONE, Key::NONE);

	MouseEnterCloser *closer = add_window_with_closer(root);
	Window *w = closer->get_window();
	old_closer->closed_on_exit = w;

	ERR_PRINT_OFF; // Developer builds warn about an enter without an exit before.
	SEND_GUI_MOUSE_MOTION_EVENT(Point2i(10, 10), MouseButtonMask::NONE, Key::NONE);
	ERR_PRINT_ON;
	CHECK_FALSE(w->is_visible());
	CHECK(closer->notifications == 0);

	Ref<InputEventMouseMotion> motion;
	motion.instantiate();
	motion->set_position(Point2i(20, 20));
	root->push_input(motion);
	CHECK(closer->signals == 0);

	old_closer->closed_on_exit = nullptr;
	Window *old_window = old_closer->get_window();
	old_window->hide();
	memdelete(old_window);
	memdelete(w);
}

TEST_CASE("[Window] The mode event is the last window event") {
	CHECK(int(DisplayServerEnums::WINDOW_EVENT_MODE_CHANGED) == 10);
	CHECK(ClassDB::get_integer_constant("DisplayServer", "WINDOW_EVENT_MODE_CHANGED") == 10);
}

} // namespace TestWindow
