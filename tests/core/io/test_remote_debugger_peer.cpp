/**************************************************************************/
/*  test_remote_debugger_peer.cpp                                         */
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

TEST_FORCE_LINK(test_remote_debugger_peer)

#include "core/config/project_settings.h"
#include "core/debugger/remote_debugger_peer.h"
#include "core/io/stream_peer_tcp.h"
#include "core/io/tcp_server.h"
#include "core/os/os.h"

namespace TestRemoteDebuggerPeer {

static const uint64_t MAX_WAIT_MSEC = 3000;

// A game and an editor, connected on this computer.
struct Connection {
	const String setting = "network/limits/debugger/max_queued_messages";
	Variant previous_limit;
	Ref<TCPServer> server;
	Ref<RemoteDebuggerPeer> game;
	Ref<RemoteDebuggerPeer> editor;

	explicit Connection(int p_max_queued_messages) {
		previous_limit = ProjectSettings::get_singleton()->get_setting(setting);
		ProjectSettings::get_singleton()->set_setting(setting, p_max_queued_messages);

		server.instantiate();
		REQUIRE(server->listen(0, IPAddress("127.0.0.1")) == OK);
		game = RemoteDebuggerPeerTCP::create_tcp(vformat("tcp://127.0.0.1:%d", server->get_local_port()));
		REQUIRE(game.is_valid());
		const uint64_t begin = OS::get_singleton()->get_ticks_msec();
		while (!server->is_connection_available() && OS::get_singleton()->get_ticks_msec() - begin < MAX_WAIT_MSEC) {
			OS::get_singleton()->delay_usec(1000);
		}
		REQUIRE(server->is_connection_available());
		editor = Ref<RemoteDebuggerPeer>(memnew(RemoteDebuggerPeerTCP(server->take_connection())));
	}
	~Connection() {
		ProjectSettings::get_singleton()->set_setting(setting, previous_limit);
	}

	// Reads until so many messages are there, or too much time has passed.
	Vector<int> read(int p_count) {
		Vector<int> values;
		const uint64_t begin = OS::get_singleton()->get_ticks_msec();
		while (values.size() < p_count && OS::get_singleton()->get_ticks_msec() - begin < MAX_WAIT_MSEC) {
			if (editor->has_message()) {
				values.push_back(editor->get_message()[0]);
			} else {
				OS::get_singleton()->delay_usec(1000);
			}
		}
		return values;
	}
};

TEST_CASE("[RemoteDebuggerPeer] Messages right before the end still arrive") {
	Connection connection(2048);
	OS::get_singleton()->delay_usec(3000); // The thread sleeps now, so it cannot send them itself.
	Vector<int> sent;
	for (int i = 0; i < 100; i++) {
		REQUIRE(connection.game->put_message(Array{ i }) == OK);
		sent.push_back(i);
	}
	connection.game->close();
	CHECK(connection.read(sent.size()) == sent);
}

TEST_CASE("[RemoteDebuggerPeer] A full queue says so and has room again later") {
	Connection connection(2);
	Vector<int> sent;
	// The thread may empty the queue between two messages, so try more than two.
	for (int i = 0; i < 10000 && connection.game->can_put_message(); i++) {
		REQUIRE(connection.game->put_message(Array{ i }) == OK);
		sent.push_back(i);
	}
	const uint64_t begin = OS::get_singleton()->get_ticks_msec();
	while (!connection.game->can_put_message() && OS::get_singleton()->get_ticks_msec() - begin < MAX_WAIT_MSEC) {
		OS::get_singleton()->delay_usec(1000);
	}
	CHECK(connection.game->can_put_message());
	CHECK(connection.read(sent.size()) == sent);
}

} // namespace TestRemoteDebuggerPeer
