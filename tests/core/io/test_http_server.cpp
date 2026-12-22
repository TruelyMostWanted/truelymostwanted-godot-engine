/**************************************************************************/
/*  test_http_server.cpp                                                  */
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

TEST_FORCE_LINK(test_http_server)

#include "core/crypto/crypto.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/http_server.h"
#include "core/io/stream_peer_tcp.h"
#include "core/io/stream_peer_tls.h"
#include "core/object/callable_mp.h"
#include "core/os/os.h"

#include <cstring>

namespace TestHTTPServer {

// Restores the setting, also when a check stops the test case.
struct SpecificErrors {
	const bool before = is_specific_errors_enabled();
	SpecificErrors(bool p_enabled) { set_specific_errors_enabled(p_enabled); }
	~SpecificErrors() { set_specific_errors_enabled(before); }
};

static const uint64_t MAX_WAIT_USEC = 3000000;

// What the handlers and the request_failed signal saw.
static Vector<int> failed_codes;
static Vector<String> failed_addresses;
static Ref<HTTPServerRequest> last_request;
static Ref<HTTPServerResponse> kept_response;
static Ref<HTTPServer> stop_target;
static int handler_calls = 0;
static Error late_error = OK;
static String handler_name;
static String received_text;
static Variant received_json;

// The certificate of the last TLS server; the test client trusts it (no system CA list in tests).
static Ref<X509Certificate> server_certificate;

static void reset_state() {
	server_certificate.unref();
	failed_codes.clear();
	failed_addresses.clear();
	last_request.unref();
	kept_response.unref();
	stop_target.unref();
	handler_calls = 0;
	late_error = OK;
	handler_name = String();
	received_text = String();
	received_json = Variant();
}

static void record_failed(const String &p_address, int p_status_code) {
	failed_addresses.push_back(p_address);
	failed_codes.push_back(p_status_code);
}

static void handle_echo(const Ref<HTTPServerRequest> &p_request, const Ref<HTTPServerResponse> &p_response) {
	handler_calls++;
	handler_name = "echo";
	last_request = p_request;
	p_response->send_text(200, "path=" + p_request->get_path());
}

static void handle_exact(const Ref<HTTPServerRequest> &p_request, const Ref<HTTPServerResponse> &p_response) {
	handler_calls++;
	handler_name = "exact";
	last_request = p_request;
	p_response->send_text(200, "exact");
}

static void handle_body(const Ref<HTTPServerRequest> &p_request, const Ref<HTTPServerResponse> &p_response) {
	handler_calls++;
	last_request = p_request;
	p_response->send(200, p_request->get_body(), "application/octet-stream");
}

static void handle_text(const Ref<HTTPServerRequest> &p_request, const Ref<HTTPServerResponse> &p_response) {
	handler_calls++;
	last_request = p_request;
	received_text = p_request->get_text();
	received_json = p_request->get_json();
	p_response->send_text(200, "ok");
}

static void handle_keep(const Ref<HTTPServerRequest> &p_request, const Ref<HTTPServerResponse> &p_response) {
	handler_calls++;
	last_request = p_request;
	kept_response = p_response;
}

static void handle_stop(const Ref<HTTPServerRequest> &, const Ref<HTTPServerResponse> &p_response) {
	handler_calls++;
	kept_response = p_response;
	stop_target->stop();
}

static PackedByteArray bytes_of(const char *p_text) {
	PackedByteArray bytes;
	const int length = static_cast<int>(strlen(p_text));
	bytes.resize(length);
	if (length > 0) {
		memcpy(bytes.ptrw(), p_text, length);
	}
	return bytes;
}

static String text_of(const PackedByteArray &p_bytes) {
	return String::latin1(Span<char>(reinterpret_cast<const char *>(p_bytes.ptr()), p_bytes.size()));
}

struct Client {
	Ref<StreamPeerTCP> tcp;
	PackedByteArray received;
	bool closed = false;
};

// Polls the server and the client once, reads what arrived.
static void step(const Ref<HTTPServer> &p_server, Client &p_client) {
	p_server->poll();
	if (p_client.closed) {
		return;
	}
	p_client.tcp->poll();
	const StreamPeerTCP::Status status = p_client.tcp->get_status();
	if (status == StreamPeerTCP::STATUS_CONNECTING) {
		// macOS finishes a connect to localhost only after a later poll; Linux and Windows on the first.
		return;
	}
	if (status != StreamPeerTCP::STATUS_CONNECTED) {
		p_client.closed = true;
		return;
	}
	const int available = p_client.tcp->get_available_bytes();
	if (available > 0) {
		const int old_size = p_client.received.size();
		p_client.received.resize(old_size + available);
		int read = 0;
		p_client.tcp->get_partial_data(p_client.received.ptrw() + old_size, available, read);
		p_client.received.resize(old_size + read);
	}
}

template <typename F>
static void pump(const Ref<HTTPServer> &p_server, Client &p_client, F p_done) {
	const uint64_t start = OS::get_singleton()->get_ticks_usec();
	while (!p_done() && OS::get_singleton()->get_ticks_usec() - start < MAX_WAIT_USEC) {
		step(p_server, p_client);
		OS::get_singleton()->delay_usec(1000);
	}
}

static Client connect_client(const Ref<HTTPServer> &p_server, const IPAddress &p_address = IPAddress("127.0.0.1")) {
	Client client;
	client.tcp.instantiate();
	REQUIRE_EQ(client.tcp->connect_to_host(p_address, p_server->get_local_port()), OK);
	pump(p_server, client, [&]() {
		return client.tcp->get_status() == StreamPeerTCP::STATUS_CONNECTED || client.tcp->get_status() == StreamPeerTCP::STATUS_ERROR;
	});
	REQUIRE_EQ(client.tcp->get_status(), StreamPeerTCP::STATUS_CONNECTED);
	return client;
}

static void put(Client &p_client, const PackedByteArray &p_bytes) {
	REQUIRE_EQ(p_client.tcp->put_data(p_bytes.ptr(), p_bytes.size()), OK);
}

// Sends one raw request and returns the whole answer once the server closed the connection.
static String exchange(const Ref<HTTPServer> &p_server, const PackedByteArray &p_request) {
	Client client = connect_client(p_server);
	put(client, p_request);
	pump(p_server, client, [&]() { return client.closed; });
	CHECK(client.closed);
	return text_of(client.received);
}

static String exchange(const Ref<HTTPServer> &p_server, const char *p_request) {
	return exchange(p_server, bytes_of(p_request));
}

static int status_of(const String &p_answer) {
	if (!p_answer.begins_with("HTTP/1.1 ")) {
		return 0;
	}
	return p_answer.substr(9, 3).to_int();
}

static String body_of(const String &p_answer) {
	const int end = p_answer.find("\r\n\r\n");
	return end < 0 ? String() : p_answer.substr(end + 4);
}

static Ref<HTTPServer> make_server(const String &p_bind_address = "127.0.0.1") {
	reset_state();
	Ref<HTTPServer> server;
	server.instantiate();
	server->connect("request_failed", callable_mp_static(&record_failed));
	server->add_route(HTTPClient::METHOD_GET, "/", callable_mp_static(&handle_echo));
	// The parser cases wait for the server to close; keep-alive has its own cases.
	server->set_keep_alive(false);
	const Error err = server->listen(0, p_bind_address);
	if (err != OK) {
		server.unref();
	}
	return server;
}

static void check_status(const Ref<HTTPServer> &p_server, const char *p_request, int p_status_code) {
	failed_codes.clear();
	const String answer = exchange(p_server, p_request);
	INFO(p_request);
	CHECK_EQ(status_of(answer), p_status_code);
	CHECK(answer.contains("\r\nConnection: close\r\n"));
	REQUIRE_EQ(failed_codes.size(), 1);
	CHECK_EQ(failed_codes[0], p_status_code);
	CHECK_EQ(failed_addresses[0], "127.0.0.1");
}

TEST_CASE("[HTTPServer] format_address gives IPv4 and compressed IPv6") {
	CHECK_EQ(HTTPServer::format_address(IPAddress("127.0.0.1")), "127.0.0.1");
	CHECK_EQ(HTTPServer::format_address(IPAddress("0:0:0:0:0:0:0:1")), "::1");
	CHECK_EQ(HTTPServer::format_address(IPAddress("2001:db8:0:0:1:0:0:1")), "2001:db8::1:0:0:1");
	CHECK_EQ(HTTPServer::format_address(IPAddress("fe80:0:0:0:0:0:0:0")), "fe80::");
	CHECK_EQ(HTTPServer::format_address(IPAddress("1:0:2:3:4:5:6:7")), "1:0:2:3:4:5:6:7");
}

TEST_CASE("[HTTPServer] Listen, a valid GET and stop") {
	Ref<HTTPServer> server = make_server();
	REQUIRE(server.is_valid());
	CHECK(HTTPServer::is_available());
	CHECK_NE(server->get_local_port(), 0);

	const String answer = exchange(server, "GET /?a=1 HTTP/1.1\r\nHost: localhost\r\n\r\n");
	CHECK_EQ(status_of(answer), 200);
	CHECK_EQ(body_of(answer), "path=/");
	CHECK(answer.contains("\r\nContent-Length: 6\r\n"));
	CHECK_EQ(handler_calls, 1);
	REQUIRE(last_request.is_valid());
	CHECK_EQ(last_request->get_remote_address(), "127.0.0.1");
	CHECK_EQ(last_request->get_query_string(), "a=1");
	CHECK_FALSE(last_request->is_secure());
	CHECK(failed_codes.is_empty());

	server->stop();
	CHECK_EQ(server->get_local_port(), 0);
	reset_state();
}

TEST_CASE("[HTTPServer] listen() on a server that already listens names the cause") {
	for (const bool enabled : { true, false }) {
		SpecificErrors specific_errors(enabled);
		Ref<HTTPServer> server = make_server();
		REQUIRE(server.is_valid());
		const int port = server->get_local_port();
		ERR_PRINT_OFF;
		CHECK_EQ(server->listen(0), enabled ? ERR_ALREADY_RUNNING : ERR_ALREADY_IN_USE);
		ERR_PRINT_ON;
		CHECK_EQ(server->get_local_port(), port); // Still listens.
		server->stop();
		CHECK_EQ(server->listen(0), OK);
	}
	reset_state();
}

TEST_CASE("[HTTPServer] listen() on a taken port names the cause") {
	Ref<HTTPServer> server = make_server();
	REQUIRE(server.is_valid());
	Ref<HTTPServer> second;
	second.instantiate();
	for (const bool enabled : { true, false }) {
		SpecificErrors specific_errors(enabled);
		ERR_PRINT_OFF;
		const Error err = second->listen(server->get_local_port());
		ERR_PRINT_ON;
		CHECK_EQ(err, enabled ? ERR_PORT_IN_USE : ERR_ALREADY_IN_USE);
		CHECK_EQ(second->get_local_port(), 0);
	}
	server->stop();
	reset_state();
}

TEST_CASE("[HTTPServer] Row 1: 431 for a head above max_header_size") {
	Ref<HTTPServer> server = make_server();
	REQUIRE(server.is_valid());
	server->set_max_header_size(64);
	check_status(server, "GET /aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa HTTP/1.1\r\nHost: localhost\r\n\r\n", 431);
	check_status(server, "GET / HTTP/1.1\r\nHost: localhost\r\nX-Long: bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb\r\n\r\n", 431);
	CHECK_EQ(handler_calls, 0);
	reset_state();
}

TEST_CASE("[HTTPServer] Row 2: 400 for a malformed request line or header") {
	Ref<HTTPServer> server = make_server();
	REQUIRE(server.is_valid());
	// Bare "\n" line end.
	check_status(server, "GET / HTTP/1.1\nHost: localhost\n\n", 400);
	// Two spaces, a missing part, a target without "/", a fragment.
	check_status(server, "GET  / HTTP/1.1\r\nHost: localhost\r\n\r\n", 400);
	check_status(server, "GET /\r\nHost: localhost\r\n\r\n", 400);
	check_status(server, "GET items HTTP/1.1\r\nHost: localhost\r\n\r\n", 400);
	check_status(server, "GET /a#b HTTP/1.1\r\nHost: localhost\r\n\r\n", 400);
	// Control character, obsolete line folding, header without a colon, "\r" alone.
	check_status(server, "GET /\x01 HTTP/1.1\r\nHost: localhost\r\n\r\n", 400);
	check_status(server, "GET / HTTP/1.1\r\nHost: localhost\r\n folded\r\n\r\n", 400);
	check_status(server, "GET / HTTP/1.1\r\nHost: localhost\r\nNoColon\r\n\r\n", 400);
	check_status(server, "GET / HTTP/1.1\r\nHost: local\rhost\r\n\r\n", 400);
	CHECK_EQ(handler_calls, 0);
	reset_state();
}

TEST_CASE("[HTTPServer] Row 3: 505 for a version other than 1.0 or 1.1") {
	Ref<HTTPServer> server = make_server();
	REQUIRE(server.is_valid());
	check_status(server, "GET / HTTP/2.0\r\nHost: localhost\r\n\r\n", 505);
	check_status(server, "GET / HTTP/1.2\r\nHost: localhost\r\n\r\n", 505);
	reset_state();
}

TEST_CASE("[HTTPServer] Row 4: 501 for a method outside HTTPClient.Method") {
	Ref<HTTPServer> server = make_server();
	REQUIRE(server.is_valid());
	check_status(server, "BREW / HTTP/1.1\r\nHost: localhost\r\n\r\n", 501);
	reset_state();
}

TEST_CASE("[HTTPServer] Row 5: 400 for Host, Content-Length and path segment errors") {
	Ref<HTTPServer> server = make_server();
	REQUIRE(server.is_valid());
	check_status(server, "GET / HTTP/1.1\r\n\r\n", 400);
	check_status(server, "GET / HTTP/1.0\r\n\r\n", 400);
	check_status(server, "GET / HTTP/1.1\r\nHost: localhost\r\nHost: localhost\r\n\r\n", 400);
	check_status(server, "GET / HTTP/1.1\r\nHost: localhost:abc\r\n\r\n", 400);
	check_status(server, "GET / HTTP/1.1\r\nHost: [::1]junk\r\n\r\n", 400);
	check_status(server, "POST / HTTP/1.1\r\nHost: localhost\r\nContent-Length: 1\r\nContent-Length: 1\r\n\r\nx", 400);
	check_status(server, "POST / HTTP/1.1\r\nHost: localhost\r\nContent-Length: abc\r\n\r\n", 400);
	check_status(server, "POST / HTTP/1.1\r\nHost: localhost\r\nContent-Length: -1\r\n\r\n", 400);
	check_status(server, "POST / HTTP/1.1\r\nHost: localhost\r\nContent-Length: 1\r\nTransfer-Encoding: chunked\r\n\r\n", 400);
	check_status(server, "GET /a/../b HTTP/1.1\r\nHost: localhost\r\n\r\n", 400);
	check_status(server, "GET /./a HTTP/1.1\r\nHost: localhost\r\n\r\n", 400);
	check_status(server, "GET /a%2Fb HTTP/1.1\r\nHost: localhost\r\n\r\n", 400);
	check_status(server, "GET /a%00 HTTP/1.1\r\nHost: localhost\r\n\r\n", 400);
	check_status(server, "GET /a%FF HTTP/1.1\r\nHost: localhost\r\n\r\n", 400);
	CHECK_EQ(handler_calls, 0);
	reset_state();
}

TEST_CASE("[HTTPServer] Row 6: 403 for a Host not in allowed_hosts") {
	Ref<HTTPServer> server = make_server();
	REQUIRE(server.is_valid());
	check_status(server, "GET / HTTP/1.1\r\nHost: evil.example\r\n\r\n", 403);
	CHECK_EQ(handler_calls, 0);

	// Port ignored, case-insensitive.
	CHECK_EQ(status_of(exchange(server, "GET / HTTP/1.1\r\nHost: LOCALHOST:8080\r\n\r\n")), 200);
	server->set_allowed_hosts({ "[::1]" });
	CHECK_EQ(status_of(exchange(server, "GET / HTTP/1.1\r\nHost: [::1]:8080\r\n\r\n")), 200);
	// An empty list turns the check off.
	server->set_allowed_hosts(PackedStringArray());
	CHECK_EQ(status_of(exchange(server, "GET / HTTP/1.1\r\nHost: evil.example\r\n\r\n")), 200);
	CHECK_EQ(handler_calls, 3);
	reset_state();
}

TEST_CASE("[HTTPServer] Row 7: 411 for Transfer-Encoding alone") {
	Ref<HTTPServer> server = make_server();
	REQUIRE(server.is_valid());
	check_status(server, "POST / HTTP/1.1\r\nHost: localhost\r\nTransfer-Encoding: chunked\r\n\r\n", 411);
	reset_state();
}

TEST_CASE("[HTTPServer] Row 8: 413 for a Content-Length above max_body_size") {
	Ref<HTTPServer> server = make_server();
	REQUIRE(server.is_valid());
	server->add_route(HTTPClient::METHOD_POST, "/body", callable_mp_static(&handle_body));
	server->set_max_body_size(4);
	check_status(server, "POST /body HTTP/1.1\r\nHost: localhost\r\nContent-Length: 10\r\n\r\n0123456789", 413);
	CHECK_EQ(handler_calls, 0);

	const String answer = exchange(server, "POST /body HTTP/1.1\r\nHost: localhost\r\nContent-Length: 4\r\n\r\nabcd");
	CHECK_EQ(status_of(answer), 200);
	CHECK_EQ(body_of(answer), "abcd");
	reset_state();
}

TEST_CASE("[HTTPServer] Row 9: 100 Continue, then the body is read") {
	Ref<HTTPServer> server = make_server();
	REQUIRE(server.is_valid());
	server->add_route(HTTPClient::METHOD_POST, "/body", callable_mp_static(&handle_body));

	Client client = connect_client(server);
	put(client, bytes_of("POST /body HTTP/1.1\r\nHost: localhost\r\nContent-Length: 5\r\nExpect: 100-continue\r\n\r\n"));
	pump(server, client, [&]() { return client.received.size() >= 25 || client.closed; });
	CHECK_EQ(text_of(client.received), "HTTP/1.1 100 Continue\r\n\r\n");
	CHECK_EQ(handler_calls, 0);

	put(client, bytes_of("hello"));
	pump(server, client, [&]() { return client.closed; });
	const String answer = text_of(client.received).substr(25);
	CHECK_EQ(status_of(answer), 200);
	CHECK_EQ(body_of(answer), "hello");
	CHECK_EQ(handler_calls, 1);
	reset_state();
}

TEST_CASE("[HTTPServer] Row 10: HEAD uses the GET route without the body") {
	Ref<HTTPServer> server = make_server();
	REQUIRE(server.is_valid());
	const String answer = exchange(server, "HEAD / HTTP/1.1\r\nHost: localhost\r\n\r\n");
	CHECK_EQ(status_of(answer), 200);
	// The length of the GET body, "path=/".
	CHECK(answer.contains("\r\nContent-Length: 6\r\n"));
	CHECK(body_of(answer).is_empty());
	CHECK_EQ(handler_calls, 1);
	reset_state();
}

TEST_CASE("[HTTPServer] Row 10: 405 with Allow when only the method differs") {
	Ref<HTTPServer> server = make_server();
	REQUIRE(server.is_valid());
	const String answer = exchange(server, "POST / HTTP/1.1\r\nHost: localhost\r\nContent-Length: 0\r\n\r\n");
	CHECK_EQ(status_of(answer), 405);
	CHECK(answer.contains("\r\nAllow: GET, HEAD\r\n"));
	// Not reported through request_failed.
	CHECK(failed_codes.is_empty());
	CHECK_EQ(handler_calls, 0);
	reset_state();
}

TEST_CASE("[HTTPServer] Row 10: no route gives request_received, else 404; OPTIONS never 405") {
	Ref<HTTPServer> server = make_server();
	REQUIRE(server.is_valid());
	CHECK_EQ(status_of(exchange(server, "GET /missing HTTP/1.1\r\nHost: localhost\r\n\r\n")), 404);
	CHECK_EQ(status_of(exchange(server, "OPTIONS / HTTP/1.1\r\nHost: localhost\r\n\r\n")), 404);
	CHECK(failed_codes.is_empty());

	server->connect("request_received", callable_mp_static(&handle_exact));
	CHECK_EQ(status_of(exchange(server, "GET /missing HTTP/1.1\r\nHost: localhost\r\n\r\n")), 200);
	CHECK_EQ(status_of(exchange(server, "OPTIONS / HTTP/1.1\r\nHost: localhost\r\n\r\n")), 200);
	CHECK_EQ(handler_calls, 2);
	REQUIRE(last_request.is_valid());
	CHECK_EQ(last_request->get_method(), HTTPClient::METHOD_OPTIONS);
	reset_state();
}

TEST_CASE("[HTTPServer] Routes: parameters, query and the exact segment first") {
	Ref<HTTPServer> server = make_server();
	REQUIRE(server.is_valid());
	server->add_route(HTTPClient::METHOD_GET, "/items/{id}", callable_mp_static(&handle_echo));
	server->add_route(HTTPClient::METHOD_GET, "/items/new", callable_mp_static(&handle_exact));

	CHECK_EQ(status_of(exchange(server, "GET /items/42?sort=name+asc HTTP/1.1\r\nHost: localhost\r\nAccept: */*\r\n\r\n")), 200);
	CHECK_EQ(handler_name, "echo");
	REQUIRE(last_request.is_valid());
	CHECK_EQ(last_request->get_path(), "/items/42");
	CHECK_EQ(String(last_request->get_parameters()["id"]), "42");
	CHECK_EQ(String(last_request->get_query()["sort"]), "name asc");
	CHECK_EQ(last_request->get_header("ACCEPT"), "*/*");
	CHECK_EQ(last_request->get_raw_headers().size(), 2);

	CHECK_EQ(status_of(exchange(server, "GET /items/new HTTP/1.1\r\nHost: localhost\r\n\r\n")), 200);
	CHECK_EQ(handler_name, "exact");
	reset_state();
}

// Runs while the 500 of the server is queued and the connection is still open.
static void answer_kept(const String &, int) {
	if (kept_response.is_valid()) {
		late_error = kept_response->send_text(200, "late");
	}
}

TEST_CASE("[HTTPServer] Timeouts: 408 while reading, 500 after response_timeout") {
	bool enabled = false;
	SUBCASE("Exact causes off") {}
	SUBCASE("Exact causes on") {
		enabled = true;
	}
	SpecificErrors specific_errors(enabled);
	Ref<HTTPServer> server = make_server();
	REQUIRE(server.is_valid());
	server->set_request_timeout(0.2);
	check_status(server, "GET / HTTP/1.1\r\nHost: localhost\r\n", 408);

	server->add_route(HTTPClient::METHOD_GET, "/keep", callable_mp_static(&handle_keep));
	server->set_response_timeout(0.2);
	server->connect("request_failed", callable_mp_static(&answer_kept));
	check_status(server, "GET /keep HTTP/1.1\r\nHost: localhost\r\n\r\n", 500);
	CHECK_EQ(handler_calls, 1);
	REQUIRE(kept_response.is_valid());
	CHECK_EQ(late_error, ERR_UNAVAILABLE); // The connection was not gone yet: no exact cause.
	CHECK_EQ(kept_response->send_text(200, "late"), enabled ? ERR_CLOSED : ERR_UNAVAILABLE);
	CHECK_FALSE(kept_response->is_sent());
	reset_state();
}

TEST_CASE("[HTTPServer] A kept response sends in a later poll") {
	bool enabled = false;
	SUBCASE("Exact causes off") {}
	SUBCASE("Exact causes on") {
		enabled = true;
	}
	SpecificErrors specific_errors(enabled);
	Ref<HTTPServer> server = make_server();
	REQUIRE(server.is_valid());
	server->add_route(HTTPClient::METHOD_GET, "/keep", callable_mp_static(&handle_keep));
	server->set_response_timeout(0.0);

	Client client = connect_client(server);
	put(client, bytes_of("GET /keep HTTP/1.1\r\nHost: localhost\r\n\r\n"));
	pump(server, client, [&]() { return handler_calls == 1; });
	REQUIRE(kept_response.is_valid());
	for (int i = 0; i < 5; i++) {
		step(server, client);
	}
	CHECK(client.received.is_empty());
	CHECK_EQ(kept_response->send_text(200, "late"), OK);
	CHECK(kept_response->is_sent());
	ERR_PRINT_OFF;
	CHECK_EQ(kept_response->set_header("X-After", "1"), enabled ? ERR_ALREADY_DONE : ERR_ALREADY_IN_USE);
	CHECK_EQ(kept_response->add_header("X-After", "1"), enabled ? ERR_ALREADY_DONE : ERR_ALREADY_IN_USE);
	ERR_PRINT_ON;
	const Error sent_error = enabled ? ERR_ALREADY_DONE : ERR_UNAVAILABLE;
	CHECK_EQ(kept_response->send(200, PackedByteArray()), sent_error);
	CHECK_EQ(kept_response->send_text(200, "again"), sent_error);
	CHECK_EQ(kept_response->send_json(200, "again"), sent_error);
	CHECK_EQ(kept_response->send_file(200, "again.txt"), sent_error);
	pump(server, client, [&]() { return client.closed; });
	CHECK_EQ(kept_response->send_text(200, "again"), sent_error); // Also when the connection is closed.
	CHECK_EQ(body_of(text_of(client.received)), "late");
	CHECK(failed_codes.is_empty());
	reset_state();
}

TEST_CASE("[HTTPServer] stop() inside a handler closes every connection") {
	bool enabled = false;
	SUBCASE("Exact causes off") {}
	SUBCASE("Exact causes on") {
		enabled = true;
	}
	SpecificErrors specific_errors(enabled);
	Ref<HTTPServer> server = make_server();
	REQUIRE(server.is_valid());
	server->add_route(HTTPClient::METHOD_GET, "/stop", callable_mp_static(&handle_stop));
	stop_target = server;

	const String answer = exchange(server, "GET /stop HTTP/1.1\r\nHost: localhost\r\n\r\n");
	CHECK(answer.is_empty());
	CHECK_EQ(handler_calls, 1);
	CHECK_EQ(server->get_local_port(), 0);
	REQUIRE(kept_response.is_valid());
	CHECK_EQ(kept_response->send_text(200, "late"), enabled ? ERR_CLOSED : ERR_UNAVAILABLE);
	reset_state();
}

TEST_CASE("[HTTPServer] Invalid UTF-8 from the client gives empty text, raw query parts") {
	Ref<HTTPServer> server = make_server();
	REQUIRE(server.is_valid());
	server->add_route(HTTPClient::METHOD_POST, "/text", callable_mp_static(&handle_text));

	PackedByteArray request = bytes_of("POST /text?a=%FF&b=%41 HTTP/1.1\r\nHost: localhost\r\nContent-Length: 4\r\n\r\n");
	const uint8_t body[4] = { 0xFF, 0xFE, '{', '}' };
	for (const uint8_t byte : body) {
		request.push_back(byte);
	}
	CHECK_EQ(status_of(exchange(server, request)), 200);
	CHECK_EQ(handler_calls, 1);
	CHECK(received_text.is_empty());
	CHECK_EQ(received_json.get_type(), Variant::NIL);
	REQUIRE(last_request.is_valid());
	CHECK_EQ(String(last_request->get_query()["a"]), "%FF");
	CHECK_EQ(String(last_request->get_query()["b"]), "A");
	CHECK_EQ(last_request->get_body().size(), 4);
	reset_state();
}

TEST_CASE("[HTTPServer] IPv6 loopback client shows as ::1") {
	Ref<HTTPServer> server = make_server("::1");
	if (server.is_null()) {
		MESSAGE("No IPv6 loopback on this machine, skipped.");
		return;
	}
	Client client = connect_client(server, IPAddress("::1"));
	put(client, bytes_of("GET / HTTP/1.1\r\nHost: localhost\r\n\r\n"));
	pump(server, client, [&]() { return client.closed; });
	CHECK_EQ(status_of(text_of(client.received)), 200);
	REQUIRE(last_request.is_valid());
	CHECK_EQ(last_request->get_remote_address(), "::1");
	reset_state();
}

// A fresh key and self-signed certificate; static Refs would outlive the engine, reset_tls() drops it.
static Ref<TLSOptions> server_tls_options() {
	Ref<Crypto> crypto = Ref<Crypto>(Crypto::create());
	Ref<CryptoKey> key = crypto->generate_rsa(2048);
	server_certificate = crypto->generate_self_signed_certificate(key, "CN=localhost,O=Godot,C=DE", "20140101000000", "20340101000000");
	return TLSOptions::server(key, server_certificate);
}

static Ref<HTTPServer> make_tls_server() {
	reset_state();
	Ref<HTTPServer> server;
	server.instantiate();
	server->connect("request_failed", callable_mp_static(&record_failed));
	server->add_route(HTTPClient::METHOD_GET, "/", callable_mp_static(&handle_echo));
	server->set_keep_alive(false);
	if (server->listen(0, "127.0.0.1", server_tls_options()) != OK) {
		server.unref();
	}
	return server;
}

struct TLSClient {
	Ref<StreamPeerTCP> tcp;
	Ref<StreamPeerTLS> tls;
	PackedByteArray received;
	bool closed = false;
};

// Polls the server and the TLS client once, reads what arrived.
static void step_tls(const Ref<HTTPServer> &p_server, TLSClient &p_client) {
	p_server->poll();
	if (p_client.closed) {
		return;
	}
	p_client.tcp->poll();
	const StreamPeerTLS::Status status = p_client.tls->get_status();
	if (status != StreamPeerTLS::STATUS_HANDSHAKING && status != StreamPeerTLS::STATUS_CONNECTED) {
		p_client.closed = true;
		return;
	}
	if (status == StreamPeerTLS::STATUS_HANDSHAKING) {
		p_client.tls->poll();
		const StreamPeerTLS::Status after = p_client.tls->get_status();
		p_client.closed = after != StreamPeerTLS::STATUS_HANDSHAKING && after != StreamPeerTLS::STATUS_CONNECTED;
		return;
	}
	// Read before looking at the TCP status: `poll()` would drop an answer that arrived together
	// with the close of the server.
	uint8_t buffer[4096];
	int read = 0;
	const Error err = p_client.tls->get_partial_data(buffer, sizeof(buffer), read);
	for (int i = 0; i < read; i++) {
		p_client.received.push_back(buffer[i]);
	}
	if (err != OK || p_client.tls->get_status() != StreamPeerTLS::STATUS_CONNECTED) {
		p_client.closed = true;
	} else if (read == 0 && p_client.tcp->get_status() != StreamPeerTCP::STATUS_CONNECTED) {
		p_client.closed = true;
	}
}

template <typename F>
static void pump_tls(const Ref<HTTPServer> &p_server, TLSClient &p_client, F p_done) {
	const uint64_t start = OS::get_singleton()->get_ticks_usec();
	while (!p_done() && OS::get_singleton()->get_ticks_usec() - start < MAX_WAIT_USEC) {
		step_tls(p_server, p_client);
		OS::get_singleton()->delay_usec(1000);
	}
}

static TLSClient connect_tls_client(const Ref<HTTPServer> &p_server) {
	Client plain = connect_client(p_server);
	TLSClient client;
	client.tcp = plain.tcp;
	client.tls = Ref<StreamPeerTLS>(StreamPeerTLS::create());
	REQUIRE_EQ(client.tls->connect_to_stream(client.tcp, "localhost", TLSOptions::client_unsafe(server_certificate)), OK);
	pump_tls(p_server, client, [&]() { return client.closed || client.tls->get_status() == StreamPeerTLS::STATUS_CONNECTED; });
	REQUIRE_EQ(client.tls->get_status(), StreamPeerTLS::STATUS_CONNECTED);
	return client;
}

static String exchange_tls(const Ref<HTTPServer> &p_server, const char *p_request) {
	TLSClient client = connect_tls_client(p_server);
	const PackedByteArray bytes = bytes_of(p_request);
	REQUIRE_EQ(client.tls->put_data(bytes.ptr(), bytes.size()), OK);
	pump_tls(p_server, client, [&]() { return client.closed; });
	CHECK(client.closed);
	return text_of(client.received);
}

TEST_CASE("[HTTPServer] TLS: listen() checks the options") {
	Ref<HTTPServer> server;
	server.instantiate();
	ERR_PRINT_OFF;
	CHECK_EQ(server->listen(0, "127.0.0.1", TLSOptions::client()), ERR_INVALID_PARAMETER);
	ERR_PRINT_ON;
	CHECK_EQ(server->get_local_port(), 0);
	if (!StreamPeerTLS::is_available()) {
		MESSAGE("No TLS in this build: listen() with options returns ERR_UNAVAILABLE.");
		ERR_PRINT_OFF;
		CHECK_EQ(server->listen(0, "127.0.0.1", TLSOptions::server(Ref<CryptoKey>(), Ref<X509Certificate>())), ERR_UNAVAILABLE);
		ERR_PRINT_ON;
	}
}

TEST_CASE("[HTTPServer] TLS: a route answers over HTTPS with request.secure") {
	if (!StreamPeerTLS::is_available()) {
		MESSAGE("No TLS in this build, skipped.");
		return;
	}
	Ref<HTTPServer> server = make_tls_server();
	REQUIRE(server.is_valid());
	const String answer = exchange_tls(server, "GET /?a=1 HTTP/1.1\r\nHost: localhost\r\n\r\n");
	CHECK_EQ(status_of(answer), 200);
	CHECK_EQ(body_of(answer), "path=/");
	CHECK_EQ(handler_calls, 1);
	REQUIRE(last_request.is_valid());
	CHECK(last_request->is_secure());
	CHECK(failed_codes.is_empty());

	// A body that arrives with the head and a parser answer work the same over TLS.
	server->add_route(HTTPClient::METHOD_POST, "/body", callable_mp_static(&handle_body));
	const String echoed = exchange_tls(server, "POST /body HTTP/1.1\r\nHost: localhost\r\nContent-Length: 5\r\n\r\nhello");
	CHECK_EQ(body_of(echoed), "hello");
	CHECK_EQ(status_of(exchange_tls(server, "GET / HTTP/1.1\r\n\r\n")), 400);
	reset_state();
}

TEST_CASE("[HTTPServer] TLS: a silent or stalled client is closed without a status") {
	if (!StreamPeerTLS::is_available()) {
		MESSAGE("No TLS in this build, skipped.");
		return;
	}
	Ref<HTTPServer> server = make_tls_server();
	REQUIRE(server.is_valid());
	server->set_request_timeout(0.3);

	// Nothing sent, then only the first byte of a TLS record: both wait for the deadline.
	for (int i = 0; i < 2; i++) {
		failed_codes.clear();
		Client client = connect_client(server);
		if (i == 1) {
			const uint8_t record_type = 0x16;
			REQUIRE_EQ(client.tcp->put_data(&record_type, 1), OK);
		}
		uint64_t longest_poll = 0;
		const uint64_t start = OS::get_singleton()->get_ticks_usec();
		while (!client.closed && OS::get_singleton()->get_ticks_usec() - start < MAX_WAIT_USEC) {
			const uint64_t before = OS::get_singleton()->get_ticks_usec();
			step(server, client);
			longest_poll = MAX(longest_poll, OS::get_singleton()->get_ticks_usec() - before);
			OS::get_singleton()->delay_usec(1000);
		}
		const uint64_t elapsed = OS::get_singleton()->get_ticks_usec() - start;
		CHECK(client.closed);
		CHECK(client.received.is_empty());
		CHECK(elapsed >= 250000);
		CHECK(longest_poll < 50000);
		REQUIRE_EQ(failed_codes.size(), 1);
		CHECK_EQ(failed_codes[0], 0);
	}
	reset_state();
}

TEST_CASE("[HTTPServer] TLS: plain HTTP on the TLS port is closed, the next HTTPS client is served") {
	if (!StreamPeerTLS::is_available()) {
		MESSAGE("No TLS in this build, skipped.");
		return;
	}
	Ref<HTTPServer> server = make_tls_server();
	REQUIRE(server.is_valid());
	const String plain = exchange(server, "GET / HTTP/1.1\r\nHost: localhost\r\n\r\n");
	CHECK(plain.is_empty());
	CHECK_EQ(handler_calls, 0);
	REQUIRE_EQ(failed_codes.size(), 1);
	CHECK_EQ(failed_codes[0], 0);

	const String answer = exchange_tls(server, "GET / HTTP/1.1\r\nHost: localhost\r\n\r\n");
	CHECK_EQ(status_of(answer), 200);
	CHECK_EQ(handler_calls, 1);
	reset_state();
}

static int count_of(const String &p_text, const String &p_part) {
	int count = 0;
	for (int from = p_text.find(p_part); from >= 0; from = p_text.find(p_part, from + p_part.length())) {
		count++;
	}
	return count;
}

static Ref<HTTPServer> make_keep_alive_server() {
	Ref<HTTPServer> server = make_server();
	if (server.is_valid()) {
		server->set_keep_alive(true);
	}
	return server;
}

TEST_CASE("[HTTPServer] Keep-alive: two requests on one connection, also pipelined") {
	Ref<HTTPServer> server = make_keep_alive_server();
	REQUIRE(server.is_valid());
	CHECK(server->is_keep_alive());
	CHECK_EQ(server->get_keep_alive_timeout(), 5.0);
	CHECK_EQ(server->get_max_requests_per_connection(), 100);

	Client client = connect_client(server);
	put(client, bytes_of("GET /?n=1 HTTP/1.1\r\nHost: localhost\r\n\r\n"));
	pump(server, client, [&]() { return count_of(text_of(client.received), "path=/") == 1; });
	CHECK(text_of(client.received).contains("\r\nConnection: keep-alive\r\n"));
	put(client, bytes_of("GET /?n=2 HTTP/1.1\r\nHost: localhost\r\n\r\n"));
	pump(server, client, [&]() { return count_of(text_of(client.received), "path=/") == 2; });
	CHECK_FALSE(client.closed);
	CHECK_EQ(handler_calls, 2);
	CHECK_EQ(last_request->get_query_string(), "n=2");

	// Two requests in one write: both are answered in order.
	put(client, bytes_of("GET /?n=3 HTTP/1.1\r\nHost: localhost\r\n\r\nGET /?n=4 HTTP/1.1\r\nHost: localhost\r\n\r\n"));
	pump(server, client, [&]() { return count_of(text_of(client.received), "path=/") == 4; });
	CHECK_EQ(handler_calls, 4);
	CHECK_EQ(last_request->get_query_string(), "n=4");
	CHECK_EQ(count_of(text_of(client.received), "Connection: keep-alive"), 4);
	CHECK(failed_codes.is_empty());
	reset_state();
}

TEST_CASE("[HTTPServer] Keep-alive: Connection: close, HTTP/1.0 and the request limit close") {
	Ref<HTTPServer> server = make_keep_alive_server();
	REQUIRE(server.is_valid());

	String answer = exchange(server, "GET / HTTP/1.1\r\nHost: localhost\r\nConnection: close\r\n\r\n");
	CHECK_EQ(status_of(answer), 200);
	CHECK(answer.contains("\r\nConnection: close\r\n"));
	answer = exchange(server, "GET / HTTP/1.0\r\nHost: localhost\r\n\r\n");
	CHECK(answer.contains("\r\nConnection: close\r\n"));

	Client client = connect_client(server);
	put(client, bytes_of("GET / HTTP/1.0\r\nHost: localhost\r\nConnection: Keep-Alive\r\n\r\n"));
	pump(server, client, [&]() { return count_of(text_of(client.received), "path=/") == 1; });
	CHECK(text_of(client.received).contains("\r\nConnection: keep-alive\r\n"));
	CHECK_FALSE(client.closed);

	server->set_max_requests_per_connection(2);
	Client limited = connect_client(server);
	put(limited, bytes_of("GET / HTTP/1.1\r\nHost: localhost\r\n\r\n"));
	pump(server, limited, [&]() { return count_of(text_of(limited.received), "path=/") == 1; });
	put(limited, bytes_of("GET / HTTP/1.1\r\nHost: localhost\r\n\r\n"));
	pump(server, limited, [&]() { return limited.closed; });
	CHECK(limited.closed);
	CHECK_EQ(count_of(text_of(limited.received), "path=/"), 2);
	CHECK(text_of(limited.received).ends_with("Connection: close\r\n\r\npath=/"));

	server->set_keep_alive(false);
	answer = exchange(server, "GET / HTTP/1.1\r\nHost: localhost\r\n\r\n");
	CHECK(answer.contains("\r\nConnection: close\r\n"));
	CHECK(failed_codes.is_empty());
	reset_state();
}

TEST_CASE("[HTTPServer] Keep-alive: idle timeout closes without a status, 404 keeps the connection") {
	Ref<HTTPServer> server = make_keep_alive_server();
	REQUIRE(server.is_valid());
	server->set_keep_alive_timeout(0.2);

	Client client = connect_client(server);
	put(client, bytes_of("GET /missing HTTP/1.1\r\nHost: localhost\r\n\r\n"));
	pump(server, client, [&]() { return count_of(text_of(client.received), "Not Found") == 2; });
	CHECK_EQ(status_of(text_of(client.received)), 404);
	CHECK(text_of(client.received).contains("\r\nConnection: keep-alive\r\n"));
	put(client, bytes_of("GET / HTTP/1.1\r\nHost: localhost\r\n\r\n"));
	pump(server, client, [&]() { return count_of(text_of(client.received), "path=/") == 1; });

	const uint64_t start = OS::get_singleton()->get_ticks_usec();
	pump(server, client, [&]() { return client.closed; });
	const uint64_t elapsed = OS::get_singleton()->get_ticks_usec() - start;
	CHECK(client.closed);
	CHECK(elapsed >= 150000);
	CHECK_DURATION_BELOW(elapsed, 200000.0); // The idle timeout is 0.2 s.
	CHECK(failed_codes.is_empty());
	CHECK(text_of(client.received).ends_with("path=/"));
	reset_state();
}

TEST_CASE("[HTTPServer] Keep-alive: a kept response cannot answer a later request") {
	bool enabled = false;
	SUBCASE("Exact causes off") {}
	SUBCASE("Exact causes on") {
		enabled = true;
	}
	SpecificErrors specific_errors(enabled);
	Ref<HTTPServer> server = make_keep_alive_server();
	REQUIRE(server.is_valid());
	server->add_route(HTTPClient::METHOD_GET, "/keep", callable_mp_static(&handle_keep));
	server->set_response_timeout(0.0);

	Client client = connect_client(server);
	put(client, bytes_of("GET /keep HTTP/1.1\r\nHost: localhost\r\n\r\n"));
	pump(server, client, [&]() { return handler_calls == 1; });
	Ref<HTTPServerResponse> first = kept_response;
	REQUIRE(first.is_valid());
	CHECK_EQ(first->send_text(200, "one"), OK);
	pump(server, client, [&]() { return text_of(client.received).ends_with("one"); });

	put(client, bytes_of("GET /keep HTTP/1.1\r\nHost: localhost\r\n\r\n"));
	pump(server, client, [&]() { return handler_calls == 2; });
	REQUIRE(kept_response.is_valid());
	CHECK_NE(kept_response, first);
	CHECK_EQ(first->send_text(200, "stale"), enabled ? ERR_ALREADY_DONE : ERR_UNAVAILABLE);
	CHECK_EQ(kept_response->send_text(200, "two"), OK);
	pump(server, client, [&]() { return text_of(client.received).ends_with("two"); });
	CHECK_FALSE(text_of(client.received).contains("stale"));
	reset_state();
}

// Steps the server and every client once.
static void step_all(const Ref<HTTPServer> &p_server, Vector<Client> &p_clients) {
	for (Client &client : p_clients) {
		step(p_server, client);
	}
}

TEST_CASE("[HTTPServer] Limit per address: the connection above the limit is closed, the others work") {
	Ref<HTTPServer> server = make_server();
	REQUIRE(server.is_valid());
	CHECK_EQ(server->get_max_connections_per_address(), 8);
	server->add_route(HTTPClient::METHOD_GET, "/keep", callable_mp_static(&handle_keep));
	server->set_response_timeout(0.0);
	server->set_max_connections_per_address(2);

	Vector<Client> clients;
	clients.push_back(connect_client(server));
	clients.push_back(connect_client(server));
	for (Client &client : clients) {
		put(client, bytes_of("GET /keep HTTP/1.1\r\nHost: localhost\r\n\r\n"));
	}
	Client dummy;
	dummy.closed = true;
	pump(server, dummy, [&]() { return handler_calls == 2; });
	REQUIRE_EQ(handler_calls, 2);

	// Two more from the same address: both closed without a byte, reported once.
	for (int i = 0; i < 2; i++) {
		Client extra = connect_client(server);
		pump(server, extra, [&]() { return extra.closed; });
		CHECK(extra.closed);
		CHECK(extra.received.is_empty());
	}
	REQUIRE_EQ(failed_codes.size(), 1);
	CHECK_EQ(failed_codes[0], 0);
	CHECK_EQ(failed_addresses[0], "127.0.0.1");
	CHECK_EQ(handler_calls, 2);

	// The held connections still answer; afterwards the address may connect again.
	CHECK_EQ(kept_response->send_text(200, "held"), OK);
	const uint64_t start = OS::get_singleton()->get_ticks_usec();
	while (!(clients[0].closed || clients[1].closed) && OS::get_singleton()->get_ticks_usec() - start < MAX_WAIT_USEC) {
		step_all(server, clients);
		OS::get_singleton()->delay_usec(1000);
	}
	CHECK((text_of(clients[0].received) + text_of(clients[1].received)).ends_with("held"));
	const String answer = exchange(server, "GET / HTTP/1.1\r\nHost: localhost\r\n\r\n");
	CHECK_EQ(status_of(answer), 200);
	reset_state();
}

TEST_CASE("[HTTPServer] Limit per address: 0 is unlimited, other addresses are not affected") {
	Ref<HTTPServer> server = make_server();
	REQUIRE(server.is_valid());
	server->add_route(HTTPClient::METHOD_GET, "/keep", callable_mp_static(&handle_keep));
	server->set_response_timeout(0.0);
	server->set_max_connections_per_address(0);
	Vector<Client> clients;
	for (int i = 0; i < 10; i++) {
		clients.push_back(connect_client(server));
		put(clients.write[i], bytes_of("GET /keep HTTP/1.1\r\nHost: localhost\r\n\r\n"));
	}
	Client dummy;
	dummy.closed = true;
	pump(server, dummy, [&]() { return handler_calls == 10; });
	CHECK_EQ(handler_calls, 10);
	CHECK(failed_codes.is_empty());
	server->stop();

	// Dual-stack: 127.0.0.1 and ::1 are two addresses.
	reset_state();
	Ref<HTTPServer> dual;
	dual.instantiate();
	dual->connect("request_failed", callable_mp_static(&record_failed));
	dual->add_route(HTTPClient::METHOD_GET, "/keep", callable_mp_static(&handle_keep));
	dual->set_response_timeout(0.0);
	dual->set_keep_alive(false);
	dual->set_allowed_hosts(PackedStringArray());
	dual->set_max_connections_per_address(1);
	if (dual->listen(0, "*") != OK) {
		MESSAGE("No dual-stack listen on this machine, skipped.");
		return;
	}
	Client ipv4 = connect_client(dual);
	put(ipv4, bytes_of("GET /keep HTTP/1.1\r\nHost: localhost\r\n\r\n"));
	pump(dual, ipv4, [&]() { return handler_calls == 1; });
	REQUIRE_EQ(handler_calls, 1);
	Ref<HTTPServer> probe;
	probe.instantiate();
	if (probe->listen(0, "::1") != OK) {
		MESSAGE("No IPv6 loopback on this machine, skipped.");
		reset_state();
		return;
	}
	probe->stop();
	Client ipv6 = connect_client(dual, IPAddress("::1"));
	put(ipv6, bytes_of("GET /keep HTTP/1.1\r\nHost: localhost\r\n\r\n"));
	pump(dual, ipv6, [&]() { return handler_calls == 2 || ipv6.closed; });
	CHECK_EQ(handler_calls, 2);
	CHECK(failed_codes.is_empty());
	reset_state();
}

static const char *FILE_ROOT = "user://http_server_test_files";
static const char *SECRET_PATH = "user://http_server_test_secret.txt";
static Error last_file_error = OK;

static void handle_file_parameter(const Ref<HTTPServerRequest> &p_request, const Ref<HTTPServerResponse> &p_response) {
	handler_calls++;
	last_file_error = p_response->send_file(200, p_request->get_parameters()["name"]);
}

static void handle_file_query(const Ref<HTTPServerRequest> &p_request, const Ref<HTTPServerResponse> &p_response) {
	handler_calls++;
	last_file_error = p_response->send_file(200, p_request->get_query()["p"]);
}

static void write_file(const String &p_path, const PackedByteArray &p_bytes) {
	Ref<FileAccess> file = FileAccess::open(p_path, FileAccess::WRITE);
	REQUIRE(file.is_valid());
	file->store_buffer(p_bytes.ptr(), p_bytes.size());
}

static PackedByteArray make_pattern(int p_size) {
	PackedByteArray bytes;
	bytes.resize(p_size);
	for (int i = 0; i < p_size; i++) {
		bytes.write[i] = static_cast<uint8_t>(i % 251);
	}
	return bytes;
}

static Ref<HTTPServer> make_file_server() {
	DirAccess::make_dir_recursive_absolute(String(FILE_ROOT) + "/sub");
	write_file(String(FILE_ROOT) + "/hello.txt", bytes_of("hello file"));
	write_file(String(FILE_ROOT) + "/page.html", bytes_of("<p>page</p>"));
	write_file(String(FILE_ROOT) + "/sub/data.bin", make_pattern(200000));
	write_file(SECRET_PATH, bytes_of("top secret"));
	Ref<HTTPServer> server = make_server();
	if (server.is_valid()) {
		server->add_route(HTTPClient::METHOD_GET, "/files/{name}", callable_mp_static(&handle_file_parameter));
		server->add_route(HTTPClient::METHOD_GET, "/q", callable_mp_static(&handle_file_query));
		server->set_file_root(String(FILE_ROOT) + "/");
	}
	last_file_error = OK;
	return server;
}

static void remove_files() {
	Ref<DirAccess> dir = DirAccess::create(DirAccess::ACCESS_USERDATA);
	dir->remove(String(FILE_ROOT) + "/sub/data.bin");
	dir->remove(String(FILE_ROOT) + "/sub");
	dir->remove(String(FILE_ROOT) + "/hello.txt");
	dir->remove(String(FILE_ROOT) + "/page.html");
	dir->remove(FILE_ROOT);
	dir->remove(SECRET_PATH);
}

TEST_CASE("[HTTPServer] send_file: resolve_file_path keeps every path inside the root") {
	String path;
	CHECK_EQ(HTTPServerResponse::resolve_file_path("res://web", "a/b.txt", path), OK);
	CHECK_EQ(path, "res://web/a/b.txt");
	CHECK_EQ(HTTPServerResponse::resolve_file_path("res://", "a.txt", path), OK);
	CHECK_EQ(path, "res://a.txt");
	CHECK_EQ(HTTPServerResponse::resolve_file_path("res://web", "./a//b.txt", path), OK);
	CHECK_EQ(path, "res://web/a/b.txt");
	const char *escapes[] = { "", "..", "../secret.txt", "a/../../secret.txt", "a/..", "/etc/hosts", "//server/share", "user://secret.txt", "res://project.godot", "C:/Windows/win.ini", "a\\..\\..\\secret.txt", "file.txt:stream" };
	for (const char *escape : escapes) {
		INFO(escape);
		CHECK_EQ(HTTPServerResponse::resolve_file_path("res://web", escape, path), ERR_FILE_BAD_PATH);
	}
	CHECK_EQ(HTTPServerResponse::resolve_file_path("", "a.txt", path), ERR_FILE_BAD_PATH);
	CHECK_EQ(HTTPServerResponse::get_content_type_for_path("res://a/Index.HTML"), "text/html; charset=utf-8");
	CHECK_EQ(HTTPServerResponse::get_content_type_for_path("res://a/b.png"), "image/png");
	CHECK_EQ(HTTPServerResponse::get_content_type_for_path("res://a/b.unknown"), "application/octet-stream");
	CHECK_EQ(HTTPServerResponse::get_content_type_for_path("res://a/noextension"), "application/octet-stream");
}

TEST_CASE("[HTTPServer] send_file: files inside file_root with type and length") {
	Ref<HTTPServer> server = make_file_server();
	REQUIRE(server.is_valid());
	CHECK_EQ(server->get_file_root(), FILE_ROOT);

	String answer = exchange(server, "GET /files/hello.txt HTTP/1.1\r\nHost: localhost\r\n\r\n");
	CHECK_EQ(status_of(answer), 200);
	CHECK(answer.contains("\r\nContent-Type: text/plain; charset=utf-8\r\n"));
	CHECK(answer.contains("\r\nContent-Length: 10\r\n"));
	CHECK_EQ(body_of(answer), "hello file");
	CHECK_EQ(last_file_error, OK);

	answer = exchange(server, "GET /files/page.html HTTP/1.1\r\nHost: localhost\r\n\r\n");
	CHECK(answer.contains("\r\nContent-Type: text/html; charset=utf-8\r\n"));

	answer = exchange(server, "HEAD /files/hello.txt HTTP/1.1\r\nHost: localhost\r\n\r\n");
	CHECK_EQ(status_of(answer), 200);
	CHECK(answer.contains("\r\nContent-Length: 10\r\n"));
	CHECK(body_of(answer).is_empty());

	// 200000 bytes: four chunks of at most 64 KiB, the same bytes arrive.
	Client client = connect_client(server);
	put(client, bytes_of("GET /q?p=sub/data.bin HTTP/1.1\r\nHost: localhost\r\n\r\n"));
	pump(server, client, [&]() { return client.closed; });
	// Only the head is text: the body has NUL bytes, which the text conversion would report.
	int body_start = 0;
	while (body_start + 4 <= client.received.size() && memcmp(client.received.ptr() + body_start, "\r\n\r\n", 4) != 0) {
		body_start++;
	}
	body_start += 4;
	const String head = text_of(client.received.slice(0, body_start));
	CHECK(head.ends_with("\r\n\r\n"));
	CHECK(head.contains("\r\nContent-Type: application/octet-stream\r\n"));
	CHECK(head.contains("\r\nContent-Length: 200000\r\n"));
	REQUIRE_EQ(client.received.size() - body_start, 200000);
	const PackedByteArray expected = make_pattern(200000);
	CHECK(memcmp(client.received.ptr() + body_start, expected.ptr(), 200000) == 0);
	CHECK(failed_codes.is_empty());
	server->stop();
	remove_files();
	reset_state();
}

TEST_CASE("[HTTPServer] send_file: every escape attempt gives 404 and no file data") {
	Ref<HTTPServer> server = make_file_server();
	REQUIRE(server.is_valid());

	// Query values are decoded by the server, so "%2e%2e" arrives as "..".
	const char *escapes[] = {
		"..%2Fhttp_server_test_secret.txt",
		"sub%2F..%2F..%2Fhttp_server_test_secret.txt",
		"%2e%2e/http_server_test_secret.txt",
		"%2Fhttp_server_test_secret.txt",
		"user://http_server_test_secret.txt",
		"res://project.godot",
		"C:/Windows/win.ini",
		"sub%5C..%5C..%5Chttp_server_test_secret.txt",
	};
	for (const char *escape : escapes) {
		INFO(escape);
		const String answer = exchange(server, (String("GET /q?p=") + escape + " HTTP/1.1\r\nHost: localhost\r\n\r\n").utf8().get_data());
		CHECK_EQ(status_of(answer), 404);
		CHECK_EQ(body_of(answer), "404 Not Found\n");
		CHECK_FALSE(answer.contains("secret"));
		CHECK_EQ(last_file_error, ERR_FILE_BAD_PATH);
	}

	// Encoded twice: the name "%2e%2e" is taken as it is and does not exist.
	String answer = exchange(server, "GET /q?p=%252e%252e/http_server_test_secret.txt HTTP/1.1\r\nHost: localhost\r\n\r\n");
	CHECK_EQ(status_of(answer), 404);
	CHECK_EQ(last_file_error, ERR_FILE_NOT_FOUND);
	// In the path, "%2e%2e" is rejected by the parser before any handler (row 5).
	handler_calls = 0;
	failed_codes.clear();
	answer = exchange(server, "GET /files/%2e%2e HTTP/1.1\r\nHost: localhost\r\n\r\n");
	CHECK_EQ(status_of(answer), 400);
	CHECK_EQ(handler_calls, 0);

	answer = exchange(server, "GET /files/missing.txt HTTP/1.1\r\nHost: localhost\r\n\r\n");
	CHECK_EQ(status_of(answer), 404);
	CHECK_EQ(last_file_error, ERR_FILE_NOT_FOUND);
	answer = exchange(server, "GET /files/sub HTTP/1.1\r\nHost: localhost\r\n\r\n");
	CHECK_EQ(status_of(answer), 404);
	CHECK_EQ(last_file_error, ERR_FILE_NOT_FOUND);

	server->set_file_root("");
	answer = exchange(server, "GET /files/hello.txt HTTP/1.1\r\nHost: localhost\r\n\r\n");
	CHECK_EQ(status_of(answer), 404);
	CHECK_EQ(last_file_error, ERR_UNCONFIGURED);

	ERR_PRINT_OFF;
	server->set_file_root("C:/Windows");
	CHECK(server->get_file_root().is_empty());
	ERR_PRINT_ON;
	server->stop();
	remove_files();
	reset_state();
}

} // namespace TestHTTPServer
