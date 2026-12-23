/**************************************************************************/
/*  test_websocket_multiplayer_peer.h                                     */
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

#include "core/io/tcp_server.h"
#include "core/object/class_db.h"
#include "scene/main/multiplayer_peer.h"
#include "tests/test_macros.h"

namespace TestWebSocketMultiplayerPeer {

// Restores the setting, also when a check stops the test case.
struct SpecificErrors {
	const bool before = is_specific_errors_enabled();
	SpecificErrors(bool p_enabled) { set_specific_errors_enabled(p_enabled); }
	~SpecificErrors() { set_specific_errors_enabled(before); }
};

// Uses ClassDB so the test doesn't need the wslay headers, which are only on the module's include path.
TEST_CASE("[WebSocketMultiplayerPeer] create_server names a taken port") {
	Ref<MultiplayerPeer> peer = Object::cast_to<MultiplayerPeer>(ClassDB::instantiate("WebSocketMultiplayerPeer"));
	REQUIRE(peer.is_valid());

	// Port 0 lets the system choose a free one.
	Ref<TCPServer> holder;
	holder.instantiate();
	REQUIRE_EQ(holder->listen(0, IPAddress("127.0.0.1")), OK);
	const int port = holder->get_local_port();
	REQUIRE(port > 0);

	for (const bool enabled : { true, false }) {
		SpecificErrors specific_errors(enabled);
		ERR_PRINT_OFF;
		const int taken = peer->call("create_server", port, "127.0.0.1");
		ERR_PRINT_ON;
		CHECK_EQ(taken, int(enabled ? ERR_PORT_IN_USE : ERR_ALREADY_IN_USE));
		CHECK_EQ(peer->get_connection_status(), MultiplayerPeer::CONNECTION_DISCONNECTED);
	}

	// The same peer can try again once the port is free.
	holder->stop();
	CHECK_EQ(int(peer->call("create_server", port, "127.0.0.1")), OK);
	peer->close();
}

} // namespace TestWebSocketMultiplayerPeer
