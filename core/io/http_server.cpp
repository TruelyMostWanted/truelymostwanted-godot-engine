/**************************************************************************/
/*  http_server.cpp                                                       */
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

#include "http_server.h"

#include "core/io/stream_peer_socket.h"
#include "core/io/stream_peer_tls.h"
#include "core/object/class_db.h"
#include "core/os/os.h"
#include "core/os/thread.h"

LocalVector<HTTPServer *> HTTPServer::listening;
uint32_t HTTPServer::server_cursor = 0;
Mutex HTTPServer::listening_mutex;

bool HTTPServer::is_available() {
#ifdef WEB_ENABLED
	return false;
#else
	return true;
#endif // WEB_ENABLED
}

void HTTPServer::poll_listening_servers() {
	const uint64_t deadline_usec = OS::get_singleton()->get_ticks_usec() + ENGINE_POLL_BUDGET_USEC;

	// Take references under the lock, poll without it. A server whose last reference
	// is dropping gives a null Ref here and is skipped.
	LocalVector<Ref<HTTPServer>> servers;
	// Position of each entry in `listening`, so the cursor stays right when one was skipped.
	LocalVector<uint32_t> offsets;
	uint32_t start = 0;
	{
		MutexLock lock(listening_mutex);
		const uint32_t count = listening.size();
		if (count == 0) {
			return;
		}
		start = server_cursor % count;
		servers.reserve(count);
		offsets.reserve(count);
		for (uint32_t i = 0; i < count; i++) {
			HTTPServer *raw = listening[(start + i) % count];
			// A server never held by a Ref would be freed by the Ref below; only `poll()` polls it.
			if (!raw->is_referenced()) {
				continue;
			}
			Ref<HTTPServer> server(raw);
			if (server.is_valid()) {
				servers.push_back(server);
				offsets.push_back(i);
			}
		}
	}

	// Round robin: a server whose connections spent the budget is polled first next frame,
	// otherwise the next server is, so the first one cannot starve the others.
	uint32_t finished = 0;
	for (uint32_t i = 0; i < servers.size(); i++) {
		if (i > 0 && OS::get_singleton()->get_ticks_usec() >= deadline_usec) {
			break;
		}
		if (!servers[i]->_poll(deadline_usec)) {
			break;
		}
		finished++;
	}

	MutexLock lock(listening_mutex);
	server_cursor = start + (finished < servers.size() ? offsets[finished] : 1);
}

bool HTTPServer::_is_parameter_segment(const String &p_segment) {
	return p_segment.length() > 2 && p_segment.begins_with("{") && p_segment.ends_with("}");
}

bool HTTPServer::_is_more_specific(const Route &p_route, const Route &p_other) {
	// The first segment where one route is exact and the other is "{name}" decides.
	for (int i = 0; i < p_route.segments.size(); i++) {
		const bool parameter = _is_parameter_segment(p_route.segments[i]);
		if (parameter != _is_parameter_segment(p_other.segments[i])) {
			return !parameter;
		}
	}
	return false;
}

bool HTTPServer::_is_loopback(const IPAddress &p_address) {
	if (p_address.is_wildcard()) {
		return false;
	}
	if (p_address.is_ipv4()) {
		return p_address.get_ipv4()[0] == 127;
	}
	return p_address == IPAddress("::1");
}

String HTTPServer::format_address(const IPAddress &p_address) {
	if (!p_address.is_valid() || p_address.is_ipv4()) {
		return String(p_address);
	}
	// RFC 5952: lower-case hex, the longest run of two or more zero groups becomes "::".
	const uint8_t *bytes = p_address.get_ipv6();
	uint16_t groups[8];
	for (int i = 0; i < 8; i++) {
		groups[i] = static_cast<uint16_t>((bytes[i * 2] << 8) | bytes[i * 2 + 1]);
	}
	int best_start = -1;
	int best_length = 1;
	for (int i = 0; i < 8;) {
		if (groups[i] != 0) {
			i++;
			continue;
		}
		int end = i;
		while (end < 8 && groups[end] == 0) {
			end++;
		}
		if (end - i > best_length) {
			best_start = i;
			best_length = end - i;
		}
		i = end;
	}
	String text;
	for (int i = 0; i < 8; i++) {
		if (i == best_start) {
			text += "::";
			i += best_length - 1;
			continue;
		}
		if (!text.is_empty() && !text.ends_with(":")) {
			text += ":";
		}
		text += String::num_int64(groups[i], 16);
	}
	return text;
}

bool HTTPServer::_is_listening() const {
	return tcp_server.is_valid() && tcp_server->is_listening();
}

bool HTTPServer::_is_valid_host(const String &p_host) {
	// Only the port part is checked: after "]" or the last ":" only digits may follow.
	String port;
	if (p_host.begins_with("[")) {
		const int close = p_host.find_char(']');
		if (close < 0) {
			return false;
		}
		const String rest = p_host.substr(close + 1);
		if (rest.is_empty()) {
			return true;
		}
		if (rest[0] != (char32_t)':') {
			return false;
		}
		port = rest.substr(1);
	} else {
		const int colon = p_host.rfind_char(':');
		if (colon < 0) {
			return true;
		}
		port = p_host.substr(colon + 1);
	}
	if (port.is_empty() || port.length() > 5) {
		return false;
	}
	for (int i = 0; i < port.length(); i++) {
		if (!is_digit(port[i])) {
			return false;
		}
	}
	return true;
}

bool HTTPServer::_is_host_allowed(const String &p_host) const {
	if (allowed_hosts.is_empty()) {
		return true;
	}
	// The port is ignored; an IPv6 literal keeps its brackets in the header.
	String host = p_host;
	if (host.begins_with("[")) {
		const int close = host.find_char(']');
		if (close < 0) {
			return false;
		}
		host = host.substr(1, close - 1);
	} else {
		const int colon = host.rfind_char(':');
		if (colon >= 0) {
			host = host.substr(0, colon);
		}
	}
	for (const String &allowed : allowed_hosts) {
		String name = allowed;
		if (name.begins_with("[") && name.ends_with("]")) {
			name = name.substr(1, name.length() - 2);
		}
		if (name.nocasecmp_to(host) == 0) {
			return true;
		}
	}
	return false;
}

StreamPeerSocket *HTTPServer::_get_socket(const Ref<HTTPServerConnection> &p_connection) {
	StreamPeerSocket *socket = Object::cast_to<StreamPeerSocket>(p_connection->peer.ptr());
	if (socket) {
		return socket;
	}
	StreamPeerTLS *tls = Object::cast_to<StreamPeerTLS>(p_connection->peer.ptr());
	if (tls) {
		return Object::cast_to<StreamPeerSocket>(tls->get_stream().ptr());
	}
	return nullptr;
}

uint64_t HTTPServer::_seconds_to_usec(double p_seconds) const {
	return p_seconds > 0.0 ? static_cast<uint64_t>(p_seconds * 1000000.0) : 0;
}

bool HTTPServer::_poll(uint64_t p_deadline_usec) {
	if (!_is_listening()) {
		return true;
	}
	_accept_connections();
	const uint32_t count = connections.size();
	if (count == 0) {
		return true;
	}

	// A handler may call `stop()` or `poll()`, which change `connections`.
	LocalVector<Ref<HTTPServerConnection>> snapshot(connections);
	const uint32_t start = poll_cursor % count;
	uint32_t polled = 0;
	for (; polled < count; polled++) {
		// The budget is checked only between two connections; a running handler is never cut.
		if (polled > 0 && p_deadline_usec != 0 && OS::get_singleton()->get_ticks_usec() >= p_deadline_usec) {
			break;
		}
		_poll_connection(snapshot[(start + polled) % count]);
		if (!_is_listening()) {
			return true;
		}
	}

	const bool finished = polled == count;
	poll_cursor = finished ? 0 : (start + polled) % count;
	_remove_closed_connections();
	return finished;
}

void HTTPServer::_accept_connections() {
	// Clients above `max_connections` wait in the listen backlog, without an answer.
	while (static_cast<int>(connections.size()) < max_connections && tcp_server->is_connection_available()) {
		Ref<HTTPServerTCP> tcp = tcp_server->take_http_connection();
		if (tcp.is_null()) {
			break;
		}
		const String address = format_address(tcp->get_connected_host());
		if (max_connections_per_address > 0 && _count_connections(address) >= max_connections_per_address) {
			// Closed at once, without a status; the address keeps its other connections.
			tcp->disconnect_from_host();
			_report_refused(address);
			continue;
		}
		Ref<HTTPServerConnection> connection;
		connection.instantiate();
		connection->peer = tcp;
		connection->remote_address = address;
		connection->remote_port = tcp->get_connected_port();
		if (tls_options.is_valid()) {
			connection->secure = true;
			connection->state = HTTPServerConnection::HANDSHAKING;
		}
		connection->write_timeout_usec = _seconds_to_usec(request_timeout);
		connection->deadline_usec = OS::get_singleton()->get_ticks_usec() + connection->write_timeout_usec;
		connections.push_back(connection);
	}
}

int HTTPServer::_count_connections(const String &p_address) const {
	int count = 0;
	for (const Ref<HTTPServerConnection> &connection : connections) {
		if (connection->state != HTTPServerConnection::CLOSED && connection->remote_address == p_address) {
			count++;
		}
	}
	return count;
}

void HTTPServer::_report_refused(const String &p_address) {
	// Forget reports older than a second, so the map only holds addresses refused just now.
	const uint64_t now = OS::get_singleton()->get_ticks_usec();
	LocalVector<String> expired;
	for (const KeyValue<String, uint64_t> &entry : refused_reported_usec) {
		if (now - entry.value >= 1000000) {
			expired.push_back(entry.key);
		}
	}
	for (const String &key : expired) {
		refused_reported_usec.erase(key);
	}
	if (refused_reported_usec.has(p_address)) {
		return;
	}
	refused_reported_usec.insert(p_address, now);
	emit_signal(SNAME("request_failed"), p_address, 0);
}

void HTTPServer::_remove_closed_connections() {
	for (uint32_t i = 0; i < connections.size();) {
		if (connections[i]->state == HTTPServerConnection::CLOSED) {
			connections.remove_at(i);
			if (i < poll_cursor) {
				poll_cursor--;
			}
		} else {
			i++;
		}
	}
	if (poll_cursor >= connections.size()) {
		poll_cursor = 0;
	}
}

void HTTPServer::_poll_connection(const Ref<HTTPServerConnection> &p_connection) {
	HTTPServerConnection *connection = p_connection.ptr();
	if (connection->state == HTTPServerConnection::CLOSED) {
		return;
	}

	// While handling and writing nothing more is read: a client that half-closed after its
	// request (FIN) still gets the answer. A client that left shows up as a write error.
	StreamPeerSocket *socket = _get_socket(p_connection);
	const bool reading = connection->state == HTTPServerConnection::HANDSHAKING || connection->state == HTTPServerConnection::READING_HEAD || connection->state == HTTPServerConnection::READING_BODY;
	if (socket && reading) {
		socket->poll();
		if (socket->get_status() != StreamPeerSocket::STATUS_CONNECTED) {
			// The client left. A kept response gets `ERR_UNAVAILABLE` from `send()`; with `application/run/specific_errors`
			// `ERR_CLOSED`, or `ERR_ALREADY_DONE` if it was already sent.
			connection->close();
			return;
		}
	}

	// One deadline per state: 408 while reading, 500 while handling, close while writing.
	if (connection->deadline_usec != 0 && OS::get_singleton()->get_ticks_usec() >= connection->deadline_usec) {
		switch (connection->state) {
			case HTTPServerConnection::HANDSHAKING:
				// No status: the client cannot read an answer before the handshake ends.
				connection->close();
				emit_signal(SNAME("request_failed"), connection->remote_address, 0);
				return;
			case HTTPServerConnection::READING_HEAD:
				if (connection->head.is_empty() && connection->request_count > 0) {
					// An idle keep-alive connection: closed without a status.
					connection->close();
					return;
				}
				_fail(p_connection, 408);
				break;
			case HTTPServerConnection::READING_BODY:
				_fail(p_connection, 408);
				break;
			case HTTPServerConnection::HANDLING:
				_fail(p_connection, 500);
				break;
			case HTTPServerConnection::WRITING:
				connection->close();
				emit_signal(SNAME("request_failed"), connection->remote_address, 0);
				return;
			case HTTPServerConnection::CLOSED:
				return;
		}
	}

	if (connection->state == HTTPServerConnection::HANDSHAKING) {
		_handshake(p_connection);
	}
	if (connection->state == HTTPServerConnection::READING_HEAD) {
		_read_head(p_connection);
	}
	if (connection->state == HTTPServerConnection::READING_BODY) {
		_read_body(p_connection);
	}
	if (connection->state != HTTPServerConnection::CLOSED && !connection->out.is_empty()) {
		_write(p_connection);
	}
}

void HTTPServer::_handshake(const Ref<HTTPServerConnection> &p_connection) {
	HTTPServerConnection *connection = p_connection.ptr();
	StreamPeerTLS *tls = Object::cast_to<StreamPeerTLS>(connection->peer.ptr());
	if (tls == nullptr) {
		// A TLS record starts with 0x16 (handshake). Anything else, like plain HTTP, is closed
		// at once, without an answer and before the TLS stream prints a handshake error.
		Ref<HTTPServerTCP> tcp = connection->peer;
		uint8_t first_byte = 0;
		int received = 0;
		if (tcp.is_null() || tcp->get_partial_data(&first_byte, 1, received) != OK) {
			connection->close();
			return;
		}
		if (received == 0) {
			return;
		}
		Ref<StreamPeerTLS> stream;
		if (first_byte == 0x16) {
			tcp->unread(first_byte);
			stream = Ref<StreamPeerTLS>(StreamPeerTLS::create());
		}
		if (stream.is_null() || stream->accept_stream(tcp, tls_options) != OK) {
			connection->close();
			emit_signal(SNAME("request_failed"), connection->remote_address, 0);
			return;
		}
		connection->peer = stream;
		tls = stream.ptr();
	} else if (tls->get_status() == StreamPeerTLS::STATUS_HANDSHAKING) {
		tls->poll();
	}

	const StreamPeerTLS::Status status = tls->get_status();
	if (status == StreamPeerTLS::STATUS_HANDSHAKING) {
		return;
	}
	// A server-side TLS stream reports CONNECTED right after `accept_stream()`; the handshake
	// itself ends inside the first read. So the first byte of the request ends the handshake:
	// until then the client could not read a status, and the deadline closes it without one.
	uint8_t first_byte = 0;
	int received = 0;
	if (status != StreamPeerTLS::STATUS_CONNECTED || tls->get_partial_data(&first_byte, 1, received) != OK) {
		connection->close();
		emit_signal(SNAME("request_failed"), connection->remote_address, 0);
		return;
	}
	if (received == 0) {
		return;
	}
	connection->head.push_back(first_byte);
	connection->head_unscanned = true;
	connection->state = HTTPServerConnection::READING_HEAD;
}

void HTTPServer::_read_head(const Ref<HTTPServerConnection> &p_connection) {
	HTTPServerConnection *connection = p_connection.ptr();
	// Never hold more than one byte above the limit: that byte already decides 431.
	// Read without asking for the available bytes first: a TLS stream only knows them after a read.
	const int old_size = connection->head.size();
	const int to_read = max_header_size + 1 - old_size;
	int received = 0;
	if (to_read > 0) {
		connection->head.resize(old_size + to_read);
		if (connection->peer->get_partial_data(connection->head.ptr() + old_size, to_read, received) != OK) {
			connection->close();
			return;
		}
		connection->head.resize(old_size + received);
	}
	if (received <= 0 && !connection->head_unscanned) {
		return;
	}
	if (old_size == 0 && connection->request_count > 0) {
		// The first byte of the next request on a kept connection: `request_timeout` starts now.
		connection->deadline_usec = OS::get_singleton()->get_ticks_usec() + _seconds_to_usec(request_timeout);
	}
	const int scan_from = connection->head_unscanned ? 0 : old_size;
	connection->head_unscanned = false;

	int head_size = 0;
	const uint8_t *bytes = connection->head.ptr();
	const int size = connection->head.size();
	for (int i = scan_from; i < size; i++) {
		if (bytes[i] != '\n') {
			continue;
		}
		if (i + 1 > max_header_size) {
			_fail(p_connection, 431);
			return;
		}
		if (i == 0 || bytes[i - 1] != '\r') {
			// A bare "\n" line end.
			_fail(p_connection, 400);
			return;
		}
		if (i >= 3 && bytes[i - 2] == '\n' && bytes[i - 3] == '\r') {
			head_size = i + 1;
			break;
		}
	}
	if (head_size == 0) {
		if (size > max_header_size) {
			_fail(p_connection, 431);
		}
		return;
	}

	const int status_code = _parse_head(p_connection, head_size);
	if (status_code != 0) {
		_fail(p_connection, status_code);
		return;
	}

	// Body bytes that came with the head move into the request; the rest is read in place.
	HTTPServerRequest *request = connection->request.ptr();
	request->body.resize(connection->content_length);
	const int64_t body_part = MIN(static_cast<int64_t>(size - head_size), connection->content_length);
	if (body_part > 0) {
		memcpy(request->body.ptrw(), bytes + head_size, body_part);
	}
	connection->body_received = body_part;
	// Bytes after the body belong to the next request (pipelining) and stay in `head`.
	const int next_start = head_size + static_cast<int>(body_part);
	const int next_size = size - next_start;
	if (next_size > 0) {
		memmove(connection->head.ptr(), connection->head.ptr() + next_start, next_size);
		connection->head.resize(next_size);
	} else {
		connection->head.reset();
	}
	connection->state = HTTPServerConnection::READING_BODY;
}

void HTTPServer::_read_body(const Ref<HTTPServerConnection> &p_connection) {
	HTTPServerConnection *connection = p_connection.ptr();
	if (connection->body_received < connection->content_length) {
		const int to_read = static_cast<int>(connection->content_length - connection->body_received);
		int received = 0;
		uint8_t *body = connection->request->body.ptrw();
		if (connection->peer->get_partial_data(body + connection->body_received, to_read, received) != OK) {
			connection->close();
			return;
		}
		connection->body_received += received;
	}
	if (connection->body_received >= connection->content_length) {
		_dispatch(p_connection);
	}
}

void HTTPServer::_write(const Ref<HTTPServerConnection> &p_connection) {
	HTTPServerConnection *connection = p_connection.ptr();
	const StreamPeerTLS *tls = Object::cast_to<StreamPeerTLS>(connection->peer.ptr());
	if (tls && tls->get_status() != StreamPeerTLS::STATUS_CONNECTED) {
		const bool answering = connection->state == HTTPServerConnection::WRITING;
		connection->close();
		if (answering) {
			emit_signal(SNAME("request_failed"), connection->remote_address, 0);
		}
		return;
	}
	// A file body is read in chunks into `out`, so at most one chunk is in memory.
	static constexpr uint64_t FILE_CHUNK_SIZE = 65536;
	static constexpr int FILE_CHUNKS_PER_POLL = 16;
	int chunks = 0;
	while (true) {
		while (connection->out_pos < connection->out.size()) {
			int sent = 0;
			const Error err = connection->peer->put_partial_data(connection->out.ptr() + connection->out_pos, connection->out.size() - connection->out_pos, sent);
			if (err != OK) {
				const bool answering = connection->state == HTTPServerConnection::WRITING;
				connection->close();
				if (answering) {
					emit_signal(SNAME("request_failed"), connection->remote_address, 0);
				}
				return;
			}
			if (sent <= 0) {
				return;
			}
			connection->out_pos += sent;
		}
		if (connection->file.is_null()) {
			break;
		}
		if (connection->file_left == 0) {
			connection->file.unref();
			break;
		}
		if (chunks == FILE_CHUNKS_PER_POLL) {
			// The rest in the next poll; other connections get their turn.
			return;
		}
		const int size = static_cast<int>(MIN(FILE_CHUNK_SIZE, connection->file_left));
		if (connection->out.size() != size) {
			connection->out.resize(size);
		}
		if (connection->file->get_buffer(connection->out.ptrw(), size) != static_cast<uint64_t>(size)) {
			// The file changed or failed while it was sent; the client sees a short body.
			connection->close();
			emit_signal(SNAME("request_failed"), connection->remote_address, 0);
			return;
		}
		connection->out_pos = 0;
		connection->file_left -= size;
		chunks++;
		// A file answer may take longer than `request_timeout` in total: each chunk restarts it.
		connection->deadline_usec = OS::get_singleton()->get_ticks_usec() + connection->write_timeout_usec;
	}
	connection->out.clear();
	connection->out_pos = 0;
	// Done once the answer is written, unless the connection is kept. "100 Continue" keeps reading.
	if (connection->state == HTTPServerConnection::WRITING) {
		if (connection->keep_alive) {
			_wait_for_next_request(p_connection);
		} else {
			connection->close();
		}
	}
}

void HTTPServer::_wait_for_next_request(const Ref<HTTPServerConnection> &p_connection) {
	HTTPServerConnection *connection = p_connection.ptr();
	connection->state = HTTPServerConnection::READING_HEAD;
	connection->keep_alive = false;
	connection->content_length = 0;
	connection->body_received = 0;
	connection->request.unref();
	// Idle until the next request starts; bytes that already arrived start `request_timeout`.
	connection->head_unscanned = !connection->head.is_empty();
	const double seconds = connection->head_unscanned ? request_timeout : keep_alive_timeout;
	connection->deadline_usec = OS::get_singleton()->get_ticks_usec() + _seconds_to_usec(seconds);
}

int HTTPServer::_parse_head(const Ref<HTTPServerConnection> &p_connection, int p_head_size) {
	HTTPServerConnection *connection = p_connection.ptr();
	const uint8_t *bytes = connection->head.ptr();

	// Bytes: no NUL or control characters, "\r" only before "\n", the request line ASCII only.
	bool in_request_line = true;
	for (int i = 0; i < p_head_size; i++) {
		const uint8_t byte = bytes[i];
		if (byte == '\r') {
			if (i + 1 >= p_head_size || bytes[i + 1] != '\n') {
				return 400;
			}
		} else if (byte == '\n') {
			in_request_line = false;
		} else if ((byte < 0x20 && byte != '\t') || byte == 0x7F || (byte >= 0x80 && in_request_line)) {
			return 400;
		}
	}
	// Header values may hold obs-text (RFC 9110, section 5.5): read as Latin-1, never as UTF-8.
	const String text = String::latin1(Span<char>(reinterpret_cast<const char *>(bytes), p_head_size - 4));
	const Vector<String> lines = text.split("\r\n");

	// 2: request line.
	const Vector<String> parts = lines[0].split(" ");
	if (parts.size() != 3 || parts[0].is_empty() || parts[1].is_empty() || parts[2].is_empty()) {
		return 400;
	}
	const String &method_name = parts[0];
	const String &target = parts[1];
	const String &version = parts[2];
	for (int i = 0; i < method_name.length(); i++) {
		if (!HTTPServerResponse::is_token_char(method_name[i])) {
			return 400;
		}
	}
	if (!target.begins_with("/") || target.contains_char('#')) {
		return 400;
	}
	if (version.length() != 8 || !version.begins_with("HTTP/") || !is_digit(version[5]) || version[6] != (char32_t)'.' || !is_digit(version[7])) {
		return 400;
	}

	PackedStringArray raw_headers;
	int host_count = 0;
	int length_count = 0;
	bool has_transfer_encoding = false;
	String host;
	String length_text;
	String expect;
	String connection_options;
	for (int i = 1; i < lines.size(); i++) {
		const String &line = lines[i];
		// Empty lines and obsolete line folding are malformed.
		if (line.is_empty() || line[0] == ' ' || line[0] == '\t') {
			return 400;
		}
		const int colon = line.find_char(':');
		if (colon < 1) {
			return 400;
		}
		const String name = line.substr(0, colon);
		for (int j = 0; j < name.length(); j++) {
			if (!HTTPServerResponse::is_token_char(name[j])) {
				return 400;
			}
		}
		const String value = line.substr(colon + 1).strip_edges();
		raw_headers.push_back(name + ": " + value);

		const String lower = name.to_lower();
		if (lower == "host") {
			host_count++;
			host = value;
		} else if (lower == "content-length") {
			length_count++;
			length_text = value;
		} else if (lower == "transfer-encoding") {
			has_transfer_encoding = true;
		} else if (lower == "expect") {
			expect = value;
		} else if (lower == "connection") {
			connection_options += value.to_lower() + ",";
		}
	}

	// 3, 4: version and method.
	if (version != "HTTP/1.0" && version != "HTTP/1.1") {
		return 505;
	}
	int method = -1;
	for (int i = 0; i < HTTPClient::METHOD_MAX; i++) {
		if (method_name == HTTPClient::get_method_name(static_cast<HTTPClient::Method>(i))) {
			method = i;
			break;
		}
	}
	if (method < 0) {
		return 501;
	}

	// 5: Host, Content-Length, path segments.
	if (host_count != 1 || !_is_valid_host(host) || length_count > 1 || (length_count == 1 && has_transfer_encoding)) {
		return 400;
	}
	int64_t content_length = 0;
	if (length_count == 1) {
		if (length_text.is_empty() || length_text.length() > 18) {
			return 400;
		}
		for (int i = 0; i < length_text.length(); i++) {
			if (!is_digit(length_text[i])) {
				return 400;
			}
		}
		content_length = length_text.to_int();
	}
	const int question = target.find_char('?');
	const String raw_path = question < 0 ? target : target.substr(0, question);
	const String query_string = question < 0 ? String() : target.substr(question + 1);
	// Split at "/" first, then decode each segment, so a "%2F" never becomes a separator.
	String path;
	for (const String &raw_segment : raw_path.substr(1).split("/")) {
		String segment;
		if (raw_segment.containsn("%2f") || !HTTPServerRequest::decode_percent(raw_segment, false, segment)) {
			return 400;
		}
		if (segment == "." || segment == ".." || segment.contains_char('/')) {
			return 400;
		}
		path += "/" + segment;
	}

	// 6 to 8: Host allowed, length known and within the limit.
	if (!_is_host_allowed(host)) {
		return 403;
	}
	if (has_transfer_encoding) {
		return 411;
	}
	if (content_length > max_body_size) {
		return 413;
	}

	Ref<HTTPServerRequest> request;
	request.instantiate();
	request->method = static_cast<HTTPClient::Method>(method);
	request->path = path;
	request->query_string = query_string;
	request->query = HTTPServerRequest::parse_query(query_string);
	request->headers = HTTPClient::parse_headers(raw_headers);
	request->raw_headers = raw_headers;
	request->remote_address = connection->remote_address;
	request->remote_port = connection->remote_port;
	request->secure = connection->secure;
	connection->request = request;
	connection->content_length = content_length;

	// Keep-alive: HTTP/1.1 unless the client sends "close", HTTP/1.0 only with "keep-alive".
	connection->request_count++;
	bool keep = keep_alive && connection->request_count < static_cast<uint32_t>(max_requests_per_connection);
	if (keep) {
		bool has_close = false;
		bool has_keep_alive = false;
		for (const String &option : connection_options.split(",", false)) {
			const String name = option.strip_edges();
			has_close = has_close || name == "close";
			has_keep_alive = has_keep_alive || name == "keep-alive";
		}
		keep = version == "HTTP/1.1" ? !has_close : has_keep_alive;
	}
	connection->keep_alive = keep;

	// 9: the client waits for this before it sends the body.
	if (content_length > 0 && expect.nocasecmp_to("100-continue") == 0) {
		const CharString line = String("HTTP/1.1 100 Continue\r\n\r\n").ascii();
		PackedByteArray continue_bytes;
		continue_bytes.resize(line.length());
		memcpy(continue_bytes.ptrw(), line.get_data(), line.length());
		connection->queue(continue_bytes);
	}
	return 0;
}

void HTTPServer::_dispatch(const Ref<HTTPServerConnection> &p_connection) {
	HTTPServerConnection *connection = p_connection.ptr();
	Ref<HTTPServerRequest> request = connection->request;
	connection->request.unref();
	const bool head_only = request->method == HTTPClient::METHOD_HEAD;

	// 10: an exact segment wins over "{name}"; HEAD falls back to the GET route.
	const Vector<String> segments = request->path.substr(1).split("/");
	const Route *best = nullptr;
	bool path_matched = false;
	bool allowed[HTTPClient::METHOD_MAX] = {};
	for (int pass = 0; pass < 2 && best == nullptr; pass++) {
		HTTPClient::Method wanted = request->method;
		if (pass == 1) {
			if (!head_only) {
				break;
			}
			wanted = HTTPClient::METHOD_GET;
		}
		for (const Route &route : routes) {
			if (route.segments.size() != segments.size()) {
				continue;
			}
			bool matches = true;
			for (int i = 0; i < segments.size() && matches; i++) {
				matches = _is_parameter_segment(route.segments[i]) ? !segments[i].is_empty() : route.segments[i] == segments[i];
			}
			if (!matches) {
				continue;
			}
			path_matched = true;
			allowed[route.method] = true;
			if (route.method == wanted && (best == nullptr || _is_more_specific(route, *best))) {
				best = &route;
			}
		}
	}

	Ref<HTTPServerResponse> response;
	response.instantiate();
	response->connection = p_connection;
	response->head_only = head_only;
	response->request_number = connection->request_count;
	response->file_root = file_root;

	if (best != nullptr) {
		for (int i = 0; i < segments.size(); i++) {
			const String &pattern_segment = best->segments[i];
			if (_is_parameter_segment(pattern_segment)) {
				request->parameters[pattern_segment.substr(1, pattern_segment.length() - 2)] = segments[i];
			}
		}
		// Copied: the handler may change the routes.
		const Callable callable = best->callable;
		connection->state = HTTPServerConnection::HANDLING;
		connection->deadline_usec = response_timeout > 0.0 ? OS::get_singleton()->get_ticks_usec() + _seconds_to_usec(response_timeout) : 0;

		const Variant arguments[2] = { request, response };
		const Variant *argument_pointers[2] = { &arguments[0], &arguments[1] };
		Variant result;
		Callable::CallError call_error;
		callable.callp(argument_pointers, 2, result, call_error);
		if (call_error.error != Callable::CallError::CALL_OK) {
			ERR_PRINT(vformat("The route handler for \"%s\" could not be called: %s.", request->path, Variant::get_callable_error_text(callable, argument_pointers, 2, call_error)));
			if (connection->state == HTTPServerConnection::HANDLING) {
				_fail(p_connection, 500);
			}
		}
		return;
	}

	// OPTIONS never gets 405: no automatic preflight answer.
	if (path_matched && request->method != HTTPClient::METHOD_OPTIONS) {
		String allow;
		for (int i = 0; i < HTTPClient::METHOD_MAX; i++) {
			if (allowed[i] || (i == HTTPClient::METHOD_HEAD && allowed[HTTPClient::METHOD_GET])) {
				allow += String(allow.is_empty() ? "" : ", ") + HTTPClient::get_method_name(static_cast<HTTPClient::Method>(i));
			}
		}
		_answer(p_connection, 405, allow, head_only, connection->keep_alive);
		return;
	}

	if (has_connections(SNAME("request_received"))) {
		connection->state = HTTPServerConnection::HANDLING;
		connection->deadline_usec = response_timeout > 0.0 ? OS::get_singleton()->get_ticks_usec() + _seconds_to_usec(response_timeout) : 0;
		emit_signal(SNAME("request_received"), request, response);
		return;
	}
	_answer(p_connection, 404, String(), head_only, connection->keep_alive);
}

void HTTPServer::_answer(const Ref<HTTPServerConnection> &p_connection, int p_status_code, const String &p_allow, bool p_head_only, bool p_keep_alive) {
	HTTPServerConnection *connection = p_connection.ptr();
	Vector<Pair<String, String>> headers;
	if (!p_allow.is_empty()) {
		headers.push_back(Pair<String, String>("Allow", p_allow));
	}
	const CharString text = vformat("%d %s\n", p_status_code, HTTPServerResponse::get_status_text(p_status_code)).utf8();
	PackedByteArray body;
	body.resize(text.length());
	memcpy(body.ptrw(), text.get_data(), text.length());

	connection->request.unref();
	connection->keep_alive = p_keep_alive;
	if (!p_keep_alive) {
		connection->head.reset();
	}
	connection->queue(HTTPServerResponse::build_answer(p_status_code, headers, "text/plain; charset=utf-8", body, p_head_only, p_keep_alive));
	connection->start_writing();
}

void HTTPServer::_fail(const Ref<HTTPServerConnection> &p_connection, int p_status_code) {
	_answer(p_connection, p_status_code);
	// For every answer the server gives without calling a handler, except 404 and 405.
	emit_signal(SNAME("request_failed"), p_connection->remote_address, p_status_code);
}

Error HTTPServer::listen(int p_port, const String &p_bind_address, const Ref<TLSOptions> &p_tls_options) {
#ifdef WEB_ENABLED
	// Browsers cannot listen on sockets; documented, not printed.
	return ERR_UNAVAILABLE;
#else
	ERR_FAIL_COND_V_MSG(_is_listening(), pick_specific_error(ERR_ALREADY_RUNNING, ERR_ALREADY_IN_USE), "The HTTPServer is already listening. Call stop() first.");
	ERR_FAIL_COND_V_MSG(p_port < 0 || p_port > 65535, ERR_INVALID_PARAMETER, vformat("The port %d is not between 0 and 65535.", p_port));
	const IPAddress bind_address(p_bind_address);
	ERR_FAIL_COND_V_MSG(!bind_address.is_valid() && !bind_address.is_wildcard(), ERR_INVALID_PARAMETER, vformat("\"%s\" is not an IP address or \"*\".", p_bind_address));
	if (p_tls_options.is_valid()) {
		// Client options are wrong in every build, so they are reported before a missing TLS.
		ERR_FAIL_COND_V_MSG(!p_tls_options->is_server(), ERR_INVALID_PARAMETER, "HTTPServer needs server TLS options: create them with TLSOptions.server().");
		ERR_FAIL_COND_V_MSG(!StreamPeerTLS::is_available(), ERR_UNAVAILABLE, "HTTPServer cannot listen with TLS: this build has no TLS support.");
	}

	if (!allowed_hosts_set && !_is_loopback(bind_address)) {
		WARN_PRINT(vformat("HTTPServer listens on \"%s\" with the default allowed_hosts, which only accept \"localhost\" and \"127.0.0.1\". Set allowed_hosts to the names clients use, or to an empty list to turn the check off.", p_bind_address));
	}

	tls_options = p_tls_options;
	tcp_server.instantiate();
	const Error err = tcp_server->listen(p_port, bind_address);
	if (err != OK) {
		tcp_server.unref();
		return err;
	}
	MutexLock lock(listening_mutex);
	listening.push_back(this);
	return OK;
#endif // WEB_ENABLED
}

void HTTPServer::stop() {
	{
		MutexLock lock(listening_mutex);
		const int64_t index = listening.find(this);
		if (index >= 0) {
			listening.remove_at(index);
		}
	}
	if (tcp_server.is_valid()) {
		tcp_server->stop();
	}
	for (const Ref<HTTPServerConnection> &connection : connections) {
		connection->close();
	}
	connections.clear();
	poll_cursor = 0;
}

void HTTPServer::poll() {
	if (!_is_listening()) {
		return;
	}
	ERR_FAIL_COND_MSG(!Thread::is_main_thread(), "HTTPServer.poll() must be called on the main thread.");
	// Keeps this server alive when a handler drops its last reference.
	Ref<HTTPServer> keep;
	if (is_referenced()) {
		keep = Ref<HTTPServer>(this);
	}
	_poll(0);
}

int HTTPServer::get_local_port() const {
	return _is_listening() ? tcp_server->get_local_port() : 0;
}

void HTTPServer::add_route(HTTPClient::Method p_method, const String &p_pattern, const Callable &p_callable) {
	ERR_FAIL_INDEX_MSG(p_method, HTTPClient::METHOD_MAX, "Invalid HTTP method.");
	ERR_FAIL_COND_MSG(!p_pattern.begins_with("/"), vformat("The route pattern \"%s\" must start with \"/\".", p_pattern));
	ERR_FAIL_COND_MSG(!p_callable.is_valid(), "The route handler is not a valid Callable.");

	Route route;
	route.method = p_method;
	route.pattern = p_pattern;
	route.segments = p_pattern.substr(1).split("/");
	route.callable = p_callable;
	for (const String &segment : route.segments) {
		const bool has_brace = segment.contains_char('{') || segment.contains_char('}');
		ERR_FAIL_COND_MSG(has_brace && !_is_parameter_segment(segment), vformat("In the route pattern \"%s\", a \"{name}\" must fill a whole segment.", p_pattern));
	}

	for (Route &existing : routes) {
		if (existing.method == p_method && existing.pattern == p_pattern) {
			existing.callable = p_callable;
			return;
		}
	}
	routes.push_back(route);
}

void HTTPServer::remove_route(HTTPClient::Method p_method, const String &p_pattern) {
	for (uint32_t i = 0; i < routes.size(); i++) {
		if (routes[i].method == p_method && routes[i].pattern == p_pattern) {
			routes.remove_at(i);
			return;
		}
	}
	ERR_FAIL_MSG(vformat("No route for %s \"%s\".", HTTPClient::get_method_name(p_method), p_pattern));
}

void HTTPServer::set_allowed_hosts(const PackedStringArray &p_hosts) {
	allowed_hosts = p_hosts;
	allowed_hosts_set = true;
}

PackedStringArray HTTPServer::get_allowed_hosts() const {
	return allowed_hosts;
}

void HTTPServer::set_max_connections(int p_count) {
	ERR_FAIL_COND_MSG(p_count < 1, "max_connections must be at least 1.");
	max_connections = p_count;
}

int HTTPServer::get_max_connections() const {
	return max_connections;
}

void HTTPServer::set_max_header_size(int p_bytes) {
	ERR_FAIL_COND_MSG(p_bytes < 64, "max_header_size must be at least 64 bytes.");
	max_header_size = p_bytes;
}

int HTTPServer::get_max_header_size() const {
	return max_header_size;
}

void HTTPServer::set_max_body_size(int p_bytes) {
	ERR_FAIL_COND_MSG(p_bytes < 0, "max_body_size cannot be negative.");
	max_body_size = p_bytes;
}

int HTTPServer::get_max_body_size() const {
	return max_body_size;
}

void HTTPServer::set_request_timeout(double p_seconds) {
	ERR_FAIL_COND_MSG(p_seconds <= 0.0, "request_timeout must be above 0.");
	request_timeout = p_seconds;
}

double HTTPServer::get_request_timeout() const {
	return request_timeout;
}

void HTTPServer::set_response_timeout(double p_seconds) {
	ERR_FAIL_COND_MSG(p_seconds < 0.0, "response_timeout cannot be negative; 0 turns it off.");
	response_timeout = p_seconds;
}

double HTTPServer::get_response_timeout() const {
	return response_timeout;
}

void HTTPServer::set_keep_alive(bool p_enabled) {
	keep_alive = p_enabled;
}

bool HTTPServer::is_keep_alive() const {
	return keep_alive;
}

void HTTPServer::set_keep_alive_timeout(double p_seconds) {
	ERR_FAIL_COND_MSG(p_seconds <= 0.0, "keep_alive_timeout must be above 0.");
	keep_alive_timeout = p_seconds;
}

double HTTPServer::get_keep_alive_timeout() const {
	return keep_alive_timeout;
}

void HTTPServer::set_max_requests_per_connection(int p_count) {
	ERR_FAIL_COND_MSG(p_count < 1, "max_requests_per_connection must be at least 1.");
	max_requests_per_connection = p_count;
}

int HTTPServer::get_max_requests_per_connection() const {
	return max_requests_per_connection;
}

void HTTPServer::set_max_connections_per_address(int p_count) {
	ERR_FAIL_COND_MSG(p_count < 0, "max_connections_per_address cannot be negative; 0 turns the limit off.");
	max_connections_per_address = p_count;
}

int HTTPServer::get_max_connections_per_address() const {
	return max_connections_per_address;
}

void HTTPServer::set_file_root(const String &p_path) {
	if (p_path.is_empty()) {
		file_root = String();
		return;
	}
	ERR_FAIL_COND_MSG(!p_path.begins_with("res://") && !p_path.begins_with("user://"), vformat("file_root \"%s\" must be a \"res://\" or \"user://\" folder.", p_path));
	String root = p_path.simplify_path();
	for (const String &segment : root.substr(root.find("://") + 3).split("/")) {
		ERR_FAIL_COND_MSG(segment == "..", vformat("file_root \"%s\" must not contain \"..\".", p_path));
	}
	if (root.ends_with("/") && !root.ends_with("://")) {
		root = root.substr(0, root.length() - 1);
	}
	file_root = root;
}

String HTTPServer::get_file_root() const {
	return file_root;
}

void HTTPServer::_bind_methods() {
	ClassDB::bind_static_method("HTTPServer", D_METHOD("is_available"), &HTTPServer::is_available);
	ClassDB::bind_method(D_METHOD("listen", "port", "bind_address", "tls_options"), &HTTPServer::listen, DEFVAL("127.0.0.1"), DEFVAL(Ref<TLSOptions>()));
	ClassDB::bind_method(D_METHOD("stop"), &HTTPServer::stop);
	ClassDB::bind_method(D_METHOD("poll"), &HTTPServer::poll);
	ClassDB::bind_method(D_METHOD("get_local_port"), &HTTPServer::get_local_port);
	ClassDB::bind_method(D_METHOD("add_route", "method", "pattern", "callable"), &HTTPServer::add_route);
	ClassDB::bind_method(D_METHOD("remove_route", "method", "pattern"), &HTTPServer::remove_route);

	ClassDB::bind_method(D_METHOD("set_allowed_hosts", "hosts"), &HTTPServer::set_allowed_hosts);
	ClassDB::bind_method(D_METHOD("get_allowed_hosts"), &HTTPServer::get_allowed_hosts);
	ClassDB::bind_method(D_METHOD("set_max_connections", "count"), &HTTPServer::set_max_connections);
	ClassDB::bind_method(D_METHOD("get_max_connections"), &HTTPServer::get_max_connections);
	ClassDB::bind_method(D_METHOD("set_max_header_size", "bytes"), &HTTPServer::set_max_header_size);
	ClassDB::bind_method(D_METHOD("get_max_header_size"), &HTTPServer::get_max_header_size);
	ClassDB::bind_method(D_METHOD("set_max_body_size", "bytes"), &HTTPServer::set_max_body_size);
	ClassDB::bind_method(D_METHOD("get_max_body_size"), &HTTPServer::get_max_body_size);
	ClassDB::bind_method(D_METHOD("set_request_timeout", "seconds"), &HTTPServer::set_request_timeout);
	ClassDB::bind_method(D_METHOD("get_request_timeout"), &HTTPServer::get_request_timeout);
	ClassDB::bind_method(D_METHOD("set_response_timeout", "seconds"), &HTTPServer::set_response_timeout);
	ClassDB::bind_method(D_METHOD("get_response_timeout"), &HTTPServer::get_response_timeout);
	ClassDB::bind_method(D_METHOD("set_keep_alive", "enabled"), &HTTPServer::set_keep_alive);
	ClassDB::bind_method(D_METHOD("is_keep_alive"), &HTTPServer::is_keep_alive);
	ClassDB::bind_method(D_METHOD("set_keep_alive_timeout", "seconds"), &HTTPServer::set_keep_alive_timeout);
	ClassDB::bind_method(D_METHOD("get_keep_alive_timeout"), &HTTPServer::get_keep_alive_timeout);
	ClassDB::bind_method(D_METHOD("set_max_requests_per_connection", "count"), &HTTPServer::set_max_requests_per_connection);
	ClassDB::bind_method(D_METHOD("get_max_requests_per_connection"), &HTTPServer::get_max_requests_per_connection);
	ClassDB::bind_method(D_METHOD("set_max_connections_per_address", "count"), &HTTPServer::set_max_connections_per_address);
	ClassDB::bind_method(D_METHOD("get_max_connections_per_address"), &HTTPServer::get_max_connections_per_address);
	ClassDB::bind_method(D_METHOD("set_file_root", "path"), &HTTPServer::set_file_root);
	ClassDB::bind_method(D_METHOD("get_file_root"), &HTTPServer::get_file_root);

	ADD_PROPERTY(PropertyInfo(Variant::PACKED_STRING_ARRAY, "allowed_hosts"), "set_allowed_hosts", "get_allowed_hosts");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "max_connections", PROPERTY_HINT_RANGE, "1,1024,1,or_greater"), "set_max_connections", "get_max_connections");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "max_header_size", PROPERTY_HINT_RANGE, "64,65536,1,or_greater,suffix:B"), "set_max_header_size", "get_max_header_size");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "max_body_size", PROPERTY_HINT_RANGE, "0,104857600,1,or_greater,suffix:B"), "set_max_body_size", "get_max_body_size");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "request_timeout", PROPERTY_HINT_RANGE, "0.001,600,0.001,or_greater,suffix:s"), "set_request_timeout", "get_request_timeout");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "response_timeout", PROPERTY_HINT_RANGE, "0,600,0.001,or_greater,suffix:s"), "set_response_timeout", "get_response_timeout");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "keep_alive"), "set_keep_alive", "is_keep_alive");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "keep_alive_timeout", PROPERTY_HINT_RANGE, "0.001,600,0.001,or_greater,suffix:s"), "set_keep_alive_timeout", "get_keep_alive_timeout");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "max_requests_per_connection", PROPERTY_HINT_RANGE, "1,10000,1,or_greater"), "set_max_requests_per_connection", "get_max_requests_per_connection");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "max_connections_per_address", PROPERTY_HINT_RANGE, "0,1024,1,or_greater"), "set_max_connections_per_address", "get_max_connections_per_address");
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "file_root", PROPERTY_HINT_DIR), "set_file_root", "get_file_root");

	ADD_SIGNAL(MethodInfo("request_received", PropertyInfo(Variant::OBJECT, "request", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_DEFAULT, HTTPServerRequest::get_class_static()), PropertyInfo(Variant::OBJECT, "response", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_DEFAULT, HTTPServerResponse::get_class_static())));
	ADD_SIGNAL(MethodInfo("request_failed", PropertyInfo(Variant::STRING, "remote_address"), PropertyInfo(Variant::INT, "status_code")));
}

HTTPServer::~HTTPServer() {
	stop();
}
