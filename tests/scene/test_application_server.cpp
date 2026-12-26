/**************************************************************************/
/*  test_application_server.cpp                                           */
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

TEST_FORCE_LINK(test_application_server)

#include "core/debugger/engine_debugger.h"
#include "core/debugger/script_debugger.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "core/object/message_queue.h"
#include "core/templates/local_vector.h"
#include "core/templates/pair.h"
#include "scene/debugger/scene_debugger.h"
#include "scene/main/application_server.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "tests/display_server_mock.h"

namespace TestApplicationServer {

// What happened, in order. A signal is written with the answer of is_application_in_background() inside of it.
static Vector<String> events;

static void record(const String &p_event) {
	events.push_back(p_event);
}

static void record_signal(const String &p_signal) {
	events.push_back(p_signal + (ApplicationServer::get_singleton()->is_application_in_background() ? " true" : " false"));
}

static void send(int p_notification) {
	SceneTree::get_singleton()->notification(p_notification);
}

static void record_deferred() {
	callable_mp_static(&record).call_deferred("deferred call");
}

class PauseNode : public Node {
	GDCLASS(PauseNode, Node);

protected:
	void _notification(int p_what) {
		if (p_what == NOTIFICATION_APPLICATION_PAUSED) {
			record("notification");
		}
	}
};

// A game that just started, with one visible window. The server outlives the test case, so it is put back at the end.
class Game {
	LocalVector<Pair<StringName, Callable>> connections;

public:
	ApplicationServer *server = ApplicationServer::get_singleton();
	Window *root = SceneTree::get_singleton()->get_root();

	void connect(const StringName &p_signal, const Callable &p_callable, uint32_t p_flags = 0) {
		server->connect(p_signal, p_callable, p_flags);
		connections.push_back({ p_signal, p_callable });
	}

	// Handles one frame in which the only window is minimized or not.
	void frame(bool p_minimized) {
		root->set_mode(p_minimized ? Window::MODE_MINIMIZED : Window::MODE_WINDOWED);
		SceneTree::get_singleton()->process(0);
	}

	String take() {
		const String taken = String(", ").join(events);
		events.clear();
		return taken;
	}

	Game() {
		root->set_mode(Window::MODE_WINDOWED);
		server->start();
		events.clear();
		for (const char *name : { "background_entered", "background_exited", "focus_entered", "focus_exited" }) {
			connect(name, callable_mp_static(&record_signal).bind(name));
		}
	}

	~Game() {
		for (const Pair<StringName, Callable> &connection : connections) {
			if (server->is_connected(connection.first, connection.second)) {
				server->disconnect(connection.first, connection.second);
			}
		}
		send(MainLoop::NOTIFICATION_APPLICATION_RESUMED);
		send(MainLoop::NOTIFICATION_APPLICATION_FOCUS_IN);
		root->set_mode(Window::MODE_WINDOWED);
		server->start();
		events.clear();
	}
};

static const char *LEFT = "focus_exited false, background_entered true";
static const char *BACK = "background_exited false, focus_entered false";

TEST_CASE("[ApplicationServer] Only the method and the four signals are bound") {
	List<MethodInfo> methods;
	ClassDB::get_method_list("ApplicationServer", &methods, true);
	REQUIRE(methods.size() == 1);
	CHECK(methods.front()->get().name == "is_application_in_background");

	List<MethodInfo> signals;
	ClassDB::get_signal_list("ApplicationServer", &signals, true);
	CHECK(signals.size() == 4);
	for (const char *name : { "background_entered", "background_exited", "focus_entered", "focus_exited" }) {
		CHECK(ClassDB::has_signal("ApplicationServer", name, true));
	}
}

TEST_CASE("[SceneTree][ApplicationServer] Pause and return") {
	Game game;
	CHECK_FALSE(game.server->is_application_in_background());

	SUBCASE("The order is fixed and the answer changes just before its signal") {
		send(MainLoop::NOTIFICATION_APPLICATION_PAUSED);
		CHECK(game.take() == LEFT);
		CHECK(game.server->is_application_in_background());
		send(MainLoop::NOTIFICATION_APPLICATION_RESUMED);
		CHECK(game.take() == BACK);
		CHECK_FALSE(game.server->is_application_in_background());
	}

	SUBCASE("Two equal reports give one signal") {
		send(MainLoop::NOTIFICATION_APPLICATION_RESUMED);
		send(MainLoop::NOTIFICATION_APPLICATION_FOCUS_IN);
		CHECK(game.take() == "");
		send(MainLoop::NOTIFICATION_APPLICATION_PAUSED);
		send(MainLoop::NOTIFICATION_APPLICATION_PAUSED);
		CHECK(game.take() == LEFT);
		send(MainLoop::NOTIFICATION_APPLICATION_RESUMED);
		send(MainLoop::NOTIFICATION_APPLICATION_RESUMED);
		CHECK(game.take() == BACK);
	}

	SUBCASE("The node hears the notification first, a deferred call of the signal still runs") {
		PauseNode *node = memnew(PauseNode);
		game.root->add_child(node);
		game.connect("background_entered", callable_mp_static(&record_deferred));
		send(MainLoop::NOTIFICATION_APPLICATION_PAUSED);
		CHECK(game.take() == String("notification, ") + LEFT + ", deferred call");
		memdelete(node);
	}
}

TEST_CASE("[SceneTree][ApplicationServer] Focus") {
	Game game;

	SUBCASE("Lost and back alternate, the game is not in the background") {
		send(MainLoop::NOTIFICATION_APPLICATION_FOCUS_OUT);
		send(MainLoop::NOTIFICATION_APPLICATION_FOCUS_OUT);
		CHECK(game.take() == "focus_exited false");
		CHECK_FALSE(game.server->is_application_in_background());
		send(MainLoop::NOTIFICATION_APPLICATION_FOCUS_IN);
		send(MainLoop::NOTIFICATION_APPLICATION_FOCUS_IN);
		CHECK(game.take() == "focus_entered false");
	}

	SUBCASE("Waiting deferred calls do not run inside the report") {
		MessageQueue::get_singleton()->flush();
		record_deferred();
		send(MainLoop::NOTIFICATION_APPLICATION_FOCUS_OUT);
		CHECK(game.take() == "focus_exited false");
		MessageQueue::get_singleton()->flush();
		CHECK(game.take() == "deferred call");
	}

	SUBCASE("Without a visible window it is still reported") {
		game.root->set_mode(Window::MODE_MINIMIZED);
		game.server->start();
		send(MainLoop::NOTIFICATION_APPLICATION_FOCUS_OUT);
		CHECK(game.take() == "focus_exited false");
		send(MainLoop::NOTIFICATION_APPLICATION_FOCUS_IN);
		CHECK(game.take() == "focus_entered false");
	}

	SUBCASE("REQ-18: On the web the canvas is asked after the focus event") {
		DisplayServerMock *ds = (DisplayServerMock *)(DisplayServer::get_singleton());
		SceneTree *tree = SceneTree::get_singleton();
		MessageQueue::get_singleton()->flush();

		// Text input takes the focus from the canvas: no answer in between counts.
		ds->set_window_focused(false);
		tree->check_canvas_focus();
		ds->set_window_focused(true);
		MessageQueue::get_singleton()->flush();
		CHECK(game.take() == "");

		// The canvas and the page both report the loss.
		ds->set_window_focused(false);
		tree->check_canvas_focus();
		tree->check_canvas_focus();
		MessageQueue::get_singleton()->flush();
		CHECK(game.take() == "focus_exited false");

		ds->set_window_focused(true);
		tree->check_canvas_focus();
		MessageQueue::get_singleton()->flush();
		CHECK(game.take() == "focus_entered false");
	}

	SUBCASE("Lost before the game goes to the background") {
		send(MainLoop::NOTIFICATION_APPLICATION_FOCUS_OUT);
		events.clear();
		send(MainLoop::NOTIFICATION_APPLICATION_PAUSED);
		CHECK(game.take() == "background_entered true");
	}

	SUBCASE("Reported before the game is back") {
		send(MainLoop::NOTIFICATION_APPLICATION_FOCUS_OUT);
		send(MainLoop::NOTIFICATION_APPLICATION_PAUSED);
		events.clear();
		send(MainLoop::NOTIFICATION_APPLICATION_FOCUS_IN);
		CHECK(game.take() == "");
		send(MainLoop::NOTIFICATION_APPLICATION_RESUMED);
		CHECK(game.take() == BACK);
	}

	SUBCASE("Reported after the game is back") {
		send(MainLoop::NOTIFICATION_APPLICATION_FOCUS_OUT);
		send(MainLoop::NOTIFICATION_APPLICATION_PAUSED);
		events.clear();
		send(MainLoop::NOTIFICATION_APPLICATION_RESUMED);
		CHECK(game.take() == "background_exited false");
		send(MainLoop::NOTIFICATION_APPLICATION_FOCUS_IN);
		CHECK(game.take() == "focus_entered false");
	}
}

TEST_CASE("[SceneTree][ApplicationServer] Windows") {
	Game game;

	SUBCASE("Minimized and back, asked once per frame") {
		game.frame(false);
		CHECK(game.take() == "");
		game.frame(true);
		game.frame(true);
		CHECK(game.take() == LEFT);
		CHECK(game.server->is_application_in_background());
		game.frame(false);
		game.frame(false);
		CHECK(game.take() == BACK);
	}

	SUBCASE("The focus comes back for a moment while the window is minimized") {
		game.root->set_mode(Window::MODE_MINIMIZED);
		send(MainLoop::NOTIFICATION_APPLICATION_FOCUS_OUT);
		send(MainLoop::NOTIFICATION_APPLICATION_FOCUS_IN);
		send(MainLoop::NOTIFICATION_APPLICATION_FOCUS_OUT);
		CHECK(game.take() == LEFT);
		game.frame(false);
		CHECK(game.take() == "background_exited false");
		send(MainLoop::NOTIFICATION_APPLICATION_FOCUS_IN);
		CHECK(game.take() == "focus_entered false");
	}

	SUBCASE("A second window is still visible") {
		// The mock has one mode for all windows, so the answer for all windows is given directly.
		game.root->set_mode(Window::MODE_MINIMIZED);
		game.server->set_windows_visible(true);
		CHECK(game.take() == "");
		game.server->set_windows_visible(false);
		CHECK(game.take() == LEFT);
	}

	SUBCASE("A window that was never visible") {
		game.root->set_mode(Window::MODE_MINIMIZED);
		game.server->start();
		game.frame(true);
		CHECK(game.take() == "");
		CHECK_FALSE(game.server->is_application_in_background());
		game.frame(false);
		CHECK(game.take() == "");
		game.frame(true);
		CHECK(game.take() == LEFT);
	}

	SUBCASE("A pause counts without a window too") {
		game.root->set_mode(Window::MODE_MINIMIZED);
		game.server->start();
		send(MainLoop::NOTIFICATION_APPLICATION_PAUSED);
		CHECK(game.take() == LEFT);
		game.frame(true);
		send(MainLoop::NOTIFICATION_APPLICATION_RESUMED);
		CHECK(game.take() == BACK);
	}

	SUBCASE("Minimized and paused: back only when both are over") {
		game.frame(true);
		send(MainLoop::NOTIFICATION_APPLICATION_PAUSED);
		CHECK(game.take() == LEFT);
		game.frame(false);
		CHECK(game.take() == "");
		CHECK(game.server->is_application_in_background());
		send(MainLoop::NOTIFICATION_APPLICATION_RESUMED);
		CHECK(game.take() == BACK);
	}
}

TEST_CASE("[SceneTree][ApplicationServer] Picture-in-picture is not the background") {
	Game game;
	send(MainLoop::NOTIFICATION_APPLICATION_PIP_MODE_ENTERED);
	CHECK(game.take() == "");

	SUBCASE("Paused and resumed in it") {
		send(MainLoop::NOTIFICATION_APPLICATION_PAUSED);
		send(MainLoop::NOTIFICATION_APPLICATION_PIP_MODE_EXITED); // While paused: RESUMED ends it.
		CHECK_FALSE(game.server->is_application_in_background());
		send(MainLoop::NOTIFICATION_APPLICATION_RESUMED);
		CHECK(game.take() == "");
		send(MainLoop::NOTIFICATION_APPLICATION_PAUSED);
		CHECK(game.take() == LEFT);
	}

	SUBCASE("Left before the pause") {
		send(MainLoop::NOTIFICATION_APPLICATION_PIP_MODE_EXITED);
		CHECK(game.take() == "");
		send(MainLoop::NOTIFICATION_APPLICATION_PAUSED);
		CHECK(game.take() == LEFT);
	}

	SUBCASE("Closed by the platform while paused") {
		send(MainLoop::NOTIFICATION_APPLICATION_PAUSED);
		game.server->set_picture_in_picture(false);
		CHECK(game.take() == LEFT);
	}
}

TEST_CASE("[SceneTree][ApplicationServer] Picture-in-picture opened while paused ends the background") {
	Game game;
	send(MainLoop::NOTIFICATION_APPLICATION_PAUSED);
	CHECK(game.take() == LEFT);
	send(MainLoop::NOTIFICATION_APPLICATION_PIP_MODE_ENTERED);
	CHECK(game.take() == BACK);
}

TEST_CASE("[SceneTree][ApplicationServer] A handler reports something itself") {
	Game game;

	SUBCASE("Resumed inside background_entered") {
		game.connect("background_entered", callable_mp_static(&send).bind(int(MainLoop::NOTIFICATION_APPLICATION_RESUMED)));
		send(MainLoop::NOTIFICATION_APPLICATION_PAUSED);
		CHECK(game.take() == String(LEFT) + ", " + BACK);
		CHECK_FALSE(game.server->is_application_in_background());
	}

	SUBCASE("Resumed inside focus_exited") {
		game.connect("focus_exited", callable_mp_static(&send).bind(int(MainLoop::NOTIFICATION_APPLICATION_RESUMED)));
		send(MainLoop::NOTIFICATION_APPLICATION_PAUSED);
		CHECK(game.take() == "focus_exited false, focus_entered false");
	}

	SUBCASE("Paused inside background_exited") {
		game.connect("background_exited", callable_mp_static(&send).bind(int(MainLoop::NOTIFICATION_APPLICATION_PAUSED)));
		send(MainLoop::NOTIFICATION_APPLICATION_PAUSED);
		events.clear();
		send(MainLoop::NOTIFICATION_APPLICATION_RESUMED);
		CHECK(game.take() == "background_exited false, background_entered true");
		CHECK(game.server->is_application_in_background());
	}
}

TEST_CASE("[SceneTree][ApplicationServer] Quitting is not leaving") {
	Game game;
	PauseNode *node = memnew(PauseNode);
	game.root->add_child(node);
	SceneTree::get_singleton()->quit();
	send(MainLoop::NOTIFICATION_APPLICATION_FOCUS_OUT);
	send(MainLoop::NOTIFICATION_APPLICATION_PAUSED);
	game.frame(true);
	CHECK(game.take() == "notification"); // The nodes still hear it.
	CHECK_FALSE(game.server->is_application_in_background());
	memdelete(node);
}

#ifdef DEBUG_ENABLED
// Stands for the connection to the editor. The game answers nothing here.
class EditorConnection : public EngineDebugger {
public:
	virtual void send_message(const String &p_msg, const Array &p_data) override {}
	virtual void send_error(const String &p_func, const String &p_file, int p_line, const String &p_err, const String &p_descr, bool p_editor_notify, ErrorHandlerType p_type) override {}
	virtual void debug(bool p_can_continue = true, bool p_is_error_breakpoint = false) override {}

	Error receive(const Array &p_args) {
		bool captured = false;
		const Error err = capture_parse("scene", "application_pause_changed", p_args, captured);
		CHECK(captured);
		return err;
	}

	EditorConnection() {
		singleton = this;
		script_debugger = memnew(ScriptDebugger);
		SceneDebugger::initialize();
	}

	~EditorConnection() {
		SceneDebugger::deinitialize();
	}
};

TEST_CASE("[SceneTree][ApplicationServer] Simulate Background in the editor") {
	REQUIRE_FALSE(EngineDebugger::is_active());
	MessageQueue::get_singleton()->flush();
	Game game;
	EditorConnection editor;

	SUBCASE("Pressed and released, handled after the running script") {
		CHECK(editor.receive({ true }) == OK);
		CHECK(game.take() == "");
		MessageQueue::get_singleton()->flush();
		CHECK(game.take() == LEFT);
		CHECK(editor.receive({ false }) == OK);
		CHECK(game.take() == "");
		MessageQueue::get_singleton()->flush();
		CHECK(game.take() == BACK);
	}

	SUBCASE("Two equal messages give one pair of signals") {
		editor.receive({ true });
		editor.receive({ true });
		MessageQueue::get_singleton()->flush();
		CHECK(game.take() == LEFT);
	}

	SUBCASE("A message without a value") {
		ERR_PRINT_OFF;
		CHECK(editor.receive({}) == ERR_INVALID_DATA);
		ERR_PRINT_ON;
		MessageQueue::get_singleton()->flush();
		CHECK(game.take() == "");
	}

	SUBCASE("With Suspend in any order, only the button brings the game back") {
		SceneTree *tree = SceneTree::get_singleton();
		for (const bool suspend_first : { true, false }) {
			CAPTURE(suspend_first);
			if (suspend_first) {
				tree->set_suspend(true);
			}
			editor.receive({ true });
			MessageQueue::get_singleton()->flush();
			tree->set_suspend(true);
			CHECK(game.take() == LEFT);
			tree->set_suspend(false);
			CHECK(game.take() == "");
			CHECK(game.server->is_application_in_background());
			tree->set_suspend(!suspend_first);
			editor.receive({ false });
			MessageQueue::get_singleton()->flush();
			CHECK(game.take() == BACK);
			tree->set_suspend(false);
			CHECK(game.take() == "");
		}
	}
}
#endif // DEBUG_ENABLED

#ifdef TOOLS_ENABLED
TEST_CASE("[SceneTree][Editor][ApplicationServer] The editor reports nothing") {
	Game game;
	send(MainLoop::NOTIFICATION_APPLICATION_FOCUS_OUT);
	send(MainLoop::NOTIFICATION_APPLICATION_PAUSED);
	game.server->set_windows_visible(true);
	game.server->set_windows_visible(false);
	CHECK(game.take() == "");
	CHECK_FALSE(game.server->is_application_in_background());
}
#endif // TOOLS_ENABLED

} // namespace TestApplicationServer
