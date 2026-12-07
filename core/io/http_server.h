/**************************************************************************/
/*  http_server.h                                                         */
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

#include "core/crypto/crypto.h"
#include "core/io/http_client.h"
#include "core/io/http_server_connection.h"
#include "core/io/http_server_request.h"
#include "core/io/http_server_response.h"
#include "core/io/tcp_server.h"
#include "core/os/mutex.h"
#include "core/templates/hash_map.h"

// A small HTTP/1.0 and 1.1 server on top of `TCPServer`, polled by the engine every frame.
// Handlers and `poll()` run on the main thread only.
class HTTPServer : public RefCounted {
	GDCLASS(HTTPServer, RefCounted);

public:
	// Engine poll budget per frame. An estimate until it is measured (#687).
	static constexpr uint64_t ENGINE_POLL_BUDGET_USEC = 2000;

private:
	struct Route {
		HTTPClient::Method method = HTTPClient::METHOD_GET;
		String pattern;
		Vector<String> segments;
		Callable callable;
	};

	Ref<HTTPServerTCPServer> tcp_server;
	// Set by `listen()`: every accepted connection is TLS.
	Ref<TLSOptions> tls_options;
	LocalVector<Route> routes;
	LocalVector<Ref<HTTPServerConnection>> connections;
	uint32_t poll_cursor = 0;

	PackedStringArray allowed_hosts = { "localhost", "127.0.0.1" };
	// `listen()` warns about the default list on a non-loopback bind until the list was set.
	bool allowed_hosts_set = false;
	int max_connections = 32;
	int max_header_size = 8192;
	int max_body_size = 1048576;
	double request_timeout = 10.0;
	double response_timeout = 30.0;
	bool keep_alive = true;
	double keep_alive_timeout = 5.0;
	int max_requests_per_connection = 100;
	int max_connections_per_address = 8;
	// A "res://" or "user://" folder for `HTTPServerResponse.send_file()`; empty: off.
	String file_root;
	// When `request_failed` last reported a refused connection of an address, at most once per second.
	HashMap<String, uint64_t> refused_reported_usec;

	// Listening servers, polled by `poll_listening_servers()`. The Mutex guards only this list.
	static LocalVector<HTTPServer *> listening;
	static uint32_t server_cursor;
	static Mutex listening_mutex;

	static bool _is_parameter_segment(const String &p_segment);
	static bool _is_more_specific(const Route &p_route, const Route &p_other);
	static bool _is_loopback(const IPAddress &p_address);
	static bool _is_valid_host(const String &p_host);

	bool _is_listening() const;
	bool _is_host_allowed(const String &p_host) const;
	static StreamPeerSocket *_get_socket(const Ref<HTTPServerConnection> &p_connection);
	uint64_t _seconds_to_usec(double p_seconds) const;

	bool _poll(uint64_t p_deadline_usec);
	void _accept_connections();
	void _remove_closed_connections();
	int _count_connections(const String &p_address) const;
	void _report_refused(const String &p_address);
	void _poll_connection(const Ref<HTTPServerConnection> &p_connection);
	void _handshake(const Ref<HTTPServerConnection> &p_connection);
	void _read_head(const Ref<HTTPServerConnection> &p_connection);
	void _read_body(const Ref<HTTPServerConnection> &p_connection);
	void _write(const Ref<HTTPServerConnection> &p_connection);
	void _wait_for_next_request(const Ref<HTTPServerConnection> &p_connection);
	// Returns 0 when the head is valid, else the status code to answer with.
	int _parse_head(const Ref<HTTPServerConnection> &p_connection, int p_head_size);
	void _dispatch(const Ref<HTTPServerConnection> &p_connection);
	void _answer(const Ref<HTTPServerConnection> &p_connection, int p_status_code, const String &p_allow = String(), bool p_head_only = false, bool p_keep_alive = false);
	void _fail(const Ref<HTTPServerConnection> &p_connection, int p_status_code);

protected:
	static void _bind_methods();

public:
	// The address text of a client: "127.0.0.1", or IPv6 compressed ("::1"). C++ only.
	static String format_address(const IPAddress &p_address);

	static bool is_available();
	// Called by `Main::iteration()` once per frame, with `ENGINE_POLL_BUDGET_USEC`.
	static void poll_listening_servers();

	Error listen(int p_port, const String &p_bind_address = "127.0.0.1", const Ref<TLSOptions> &p_tls_options = Ref<TLSOptions>());
	void stop();
	void poll();
	int get_local_port() const;

	void add_route(HTTPClient::Method p_method, const String &p_pattern, const Callable &p_callable);
	void remove_route(HTTPClient::Method p_method, const String &p_pattern);

	void set_allowed_hosts(const PackedStringArray &p_hosts);
	PackedStringArray get_allowed_hosts() const;
	void set_max_connections(int p_count);
	int get_max_connections() const;
	void set_max_header_size(int p_bytes);
	int get_max_header_size() const;
	void set_max_body_size(int p_bytes);
	int get_max_body_size() const;
	void set_request_timeout(double p_seconds);
	double get_request_timeout() const;
	void set_response_timeout(double p_seconds);
	double get_response_timeout() const;
	void set_keep_alive(bool p_enabled);
	bool is_keep_alive() const;
	void set_keep_alive_timeout(double p_seconds);
	double get_keep_alive_timeout() const;
	void set_max_requests_per_connection(int p_count);
	int get_max_requests_per_connection() const;
	void set_max_connections_per_address(int p_count);
	int get_max_connections_per_address() const;
	void set_file_root(const String &p_path);
	String get_file_root() const;

	~HTTPServer();
};
