/**************************************************************************/
/*  test_enet_multiplayer_peer.h                                          */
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

#include "core/object/class_db.h"
#include "scene/main/multiplayer_peer.h"
#include "tests/test_macros.h"

namespace TestENetMultiplayerPeer {

// Restores the setting, also when a check stops the test case.
struct SpecificErrors {
	const bool before = is_specific_errors_enabled();
	SpecificErrors(bool p_enabled) { set_specific_errors_enabled(p_enabled); }
	~SpecificErrors() { set_specific_errors_enabled(before); }
};

// Uses ClassDB so the test doesn't need the ENet headers, which are only on the module's include path.
TEST_CASE("[ENetMultiplayerPeer] create_server sets the host channel limit") {
	Ref<MultiplayerPeer> peer = Object::cast_to<MultiplayerPeer>(ClassDB::instantiate("ENetMultiplayerPeer"));
	REQUIRE(peer.is_valid());

	SUBCASE("Default channels") {
		REQUIRE_EQ(int(peer->call("create_server", 0, 4)), OK);
		// 0 means the ENet maximum of 255.
		Object *host = peer->call("get_host");
		CHECK_EQ(int(host->call("get_max_channels")), 255);
	}

	SUBCASE("Custom channels") {
		REQUIRE_EQ(int(peer->call("create_server", 0, 4, 3)), OK);
		// 3 user channels plus the 2 reserved system channels.
		Object *host = peer->call("get_host");
		CHECK_EQ(int(host->call("get_max_channels")), 5);
	}

	peer->close();
}

TEST_CASE("[ENetMultiplayerPeer] create_server names a taken port") {
	Ref<MultiplayerPeer> peer = Object::cast_to<MultiplayerPeer>(ClassDB::instantiate("ENetMultiplayerPeer"));
	Ref<MultiplayerPeer> second = Object::cast_to<MultiplayerPeer>(ClassDB::instantiate("ENetMultiplayerPeer"));
	REQUIRE(peer.is_valid());
	REQUIRE(second.is_valid());

	// Port 0 lets the system choose a free one.
	REQUIRE_EQ(int(peer->call("create_server", 0)), OK);
	Object *host = peer->call("get_host");
	const int port = host->call("get_local_port");
	REQUIRE(port > 0);

	{
		SpecificErrors specific_errors(true);
		ERR_PRINT_OFF;
		const int taken = second->call("create_server", port);
		ERR_PRINT_ON;
		CHECK_EQ(taken, ERR_PORT_IN_USE);

		// The same peer can try again with another port.
		CHECK_EQ(int(second->call("create_server", 0)), OK);
		second->close();
	}
	{
		SpecificErrors specific_errors(false);
		ERR_PRINT_OFF;
		const int taken = second->call("create_server", port);
		ERR_PRINT_ON;
		CHECK_EQ(taken, ERR_CANT_CREATE);
	}

	peer->close();
}

TEST_CASE("[ENetMultiplayerPeer] create_server keeps the error of another cause") {
	SpecificErrors specific_errors(true);
	Ref<MultiplayerPeer> peer = Object::cast_to<MultiplayerPeer>(ClassDB::instantiate("ENetMultiplayerPeer"));
	REQUIRE(peer.is_valid());

	// Reserved for documentation (RFC 5737), so no computer has this address.
	peer->call("set_bind_ip", "192.0.2.1");
	ERR_PRINT_OFF;
	const int foreign_address = peer->call("create_server", 0);
	ERR_PRINT_ON;
	CHECK_EQ(foreign_address, ERR_CANT_CREATE);
}

} // namespace TestENetMultiplayerPeer
