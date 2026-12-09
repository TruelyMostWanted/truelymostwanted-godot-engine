/**************************************************************************/
/*  http_server_connection.cpp                                            */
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

#include "http_server_connection.h"

#include "core/io/http_server_request.h"
#include "core/io/stream_peer_socket.h"
#include "core/io/stream_peer_tls.h"
#include "core/os/os.h"

void HTTPServerConnection::queue(const PackedByteArray &p_bytes) {
	out.append_array(p_bytes);
}

void HTTPServerConnection::start_writing() {
	state = WRITING;
	deadline_usec = OS::get_singleton()->get_ticks_usec() + write_timeout_usec;
}

void HTTPServerConnection::close() {
	if (state == CLOSED) {
		return;
	}
	state = CLOSED;
	deadline_usec = 0;
	out.clear();
	out_pos = 0;
	file.unref();
	file_left = 0;
	head.reset();
	request.unref();
	if (peer.is_null()) {
		return;
	}
	StreamPeerTLS *tls = Object::cast_to<StreamPeerTLS>(peer.ptr());
	if (tls) {
		// Sends close_notify while the TCP stream below is still open; nothing is drained.
		Ref<StreamPeerTCP> tcp = tls->get_stream();
		tls->disconnect_from_stream();
		if (tcp.is_valid()) {
			tcp->disconnect_from_host();
		}
		peer.unref();
		return;
	}
	StreamPeerSocket *socket = Object::cast_to<StreamPeerSocket>(peer.ptr());
	// A client that already left has no socket to drain: reading it would print an error.
	if (socket && socket->get_status() == StreamPeerSocket::STATUS_CONNECTED) {
		// Read what the client already sent, so it gets the answer instead of a reset.
		static constexpr int DRAIN_MAX = 65536;
		uint8_t scratch[4096];
		int drained = 0;
		while (drained < DRAIN_MAX && peer->get_available_bytes() > 0) {
			int received = 0;
			if (peer->get_partial_data(scratch, sizeof(scratch), received) != OK || received <= 0) {
				break;
			}
			drained += received;
		}
	}
	if (socket) {
		socket->disconnect_from_host();
	}
	peer.unref();
}

void HTTPServerTCP::unread(uint8_t p_byte) {
	unread_byte = p_byte;
	has_unread_byte = true;
}

Error HTTPServerTCP::get_data(uint8_t *p_buffer, int p_bytes) {
	if (p_bytes <= 0 || !has_unread_byte) {
		return StreamPeerTCP::get_data(p_buffer, p_bytes);
	}
	p_buffer[0] = unread_byte;
	has_unread_byte = false;
	return p_bytes == 1 ? OK : StreamPeerTCP::get_data(p_buffer + 1, p_bytes - 1);
}

Error HTTPServerTCP::get_partial_data(uint8_t *p_buffer, int p_bytes, int &r_received) {
	if (p_bytes <= 0 || !has_unread_byte) {
		return StreamPeerTCP::get_partial_data(p_buffer, p_bytes, r_received);
	}
	p_buffer[0] = unread_byte;
	has_unread_byte = false;
	r_received = 1;
	if (p_bytes == 1) {
		return OK;
	}
	int received = 0;
	const Error err = StreamPeerTCP::get_partial_data(p_buffer + 1, p_bytes - 1, received);
	r_received += received;
	return err;
}

int HTTPServerTCP::get_available_bytes() const {
	return StreamPeerTCP::get_available_bytes() + (has_unread_byte ? 1 : 0);
}
