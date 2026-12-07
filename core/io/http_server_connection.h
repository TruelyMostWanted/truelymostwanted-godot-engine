/**************************************************************************/
/*  http_server_connection.h                                              */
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

#include "core/io/file_access.h"
#include "core/io/http_server_request.h"
#include "core/io/stream_peer.h"
#include "core/io/stream_peer_tcp.h"
#include "core/io/tcp_server.h"
#include "core/object/ref_counted.h"
#include "core/templates/local_vector.h"

// One accepted client of an `HTTPServer`, internal. The server and every live
// `HTTPServerResponse` hold a Ref, so a response can send after the server is gone.
class HTTPServerConnection : public RefCounted {
	GDCLASS(HTTPServerConnection, RefCounted);

public:
	enum State {
		// TLS only: waiting for the first byte, then for the end of the handshake.
		HANDSHAKING,
		READING_HEAD,
		READING_BODY,
		HANDLING,
		WRITING,
		CLOSED,
	};

	// `StreamPeerTCP`, or `StreamPeerTLS` once a TLS client sent its first byte.
	Ref<StreamPeer> peer;
	// Accepted on a server that listens with `TLSOptions`.
	bool secure = false;
	State state = READING_HEAD;
	// Request line and headers only, at most `max_header_size` plus one byte.
	LocalVector<uint8_t> head;
	// Bytes queued by `send()` or by the server, written by the poll.
	PackedByteArray out;
	int out_pos = 0;
	// The body of `send_file()`, read into `out` one chunk at a time while it is written.
	Ref<FileAccess> file;
	uint64_t file_left = 0;
	// 0 = no deadline. Set at accept, at the handler call and at `send()`.
	uint64_t deadline_usec = 0;
	// `request_timeout` at accept time, used from `send()` without the server.
	uint64_t write_timeout_usec = 0;

	String remote_address;
	int remote_port = 0;
	// Answer with "Connection: keep-alive" and read the next request after this one.
	bool keep_alive = false;
	// Requests parsed on this connection. A response answers only the request it was made for.
	uint32_t request_count = 0;
	// `head` holds bytes of the next request that came with the previous one, not scanned yet.
	bool head_unscanned = false;
	// The request whose body is being read.
	Ref<HTTPServerRequest> request;
	int64_t content_length = 0;
	int64_t body_received = 0;

	void queue(const PackedByteArray &p_bytes);
	void start_writing();
	void close();
};

// The TCP stream of an accepted client. The server reads the first byte of a TLS client to tell
// it from plain HTTP, then gives it back with `unread()`, so `StreamPeerTLS` reads the whole stream.
class HTTPServerTCP : public StreamPeerTCP {
	GDSOFTCLASS(HTTPServerTCP, StreamPeerTCP);

	uint8_t unread_byte = 0;
	bool has_unread_byte = false;

public:
	void unread(uint8_t p_byte);

	Error get_data(uint8_t *p_buffer, int p_bytes) override;
	Error get_partial_data(uint8_t *p_buffer, int p_bytes, int &r_received) override;
	int get_available_bytes() const override;
};

// A `TCPServer` that accepts `HTTPServerTCP` streams.
class HTTPServerTCPServer : public TCPServer {
	GDSOFTCLASS(HTTPServerTCPServer, TCPServer);

public:
	Ref<HTTPServerTCP> take_http_connection() { return _take_connection<HTTPServerTCP>(); }
};
