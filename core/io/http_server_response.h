/**************************************************************************/
/*  http_server_response.h                                                */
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

#include "core/io/http_server_connection.h"
#include "core/templates/pair.h"

// The answer to one `HTTPServerRequest`. Holds only its connection, not the server.
class HTTPServerResponse : public RefCounted {
	GDCLASS(HTTPServerResponse, RefCounted);

	friend class HTTPServer;

	Ref<HTTPServerConnection> connection;
	Vector<Pair<String, String>> headers;
	bool head_only = false;
	bool sent = false;
	// `HTTPServerConnection::request_count` when this response was made.
	uint32_t request_number = 0;
	// `HTTPServer.file_root` when this response was made; empty: `send_file()` is off.
	String file_root;

	static Error _check_header(const String &p_name, const String &p_value);
	static String _build_head(int p_status_code, const Vector<Pair<String, String>> &p_headers, const String &p_content_type, int64_t p_content_length, bool p_keep_alive);
	Error _check_sendable(int p_status_code) const;

protected:
	static void _bind_methods();

public:
	static bool is_token_char(char32_t p_char);
	static String get_status_text(int p_status_code);
	// Status line, headers, then the body unless `p_head_only`. The server always writes
	// `Content-Length` and `Connection` (`keep-alive` or `close`); such entries in `p_headers` are dropped.
	// The type for a file extension from a small table, else "application/octet-stream".
	static String get_content_type_for_path(const String &p_path);
	// Joins `p_path` to `p_root` (a "res://" or "user://" folder). `ERR_FILE_BAD_PATH` for an empty or
	// absolute path, another scheme, "..", "\\", ":" or a result outside the root.
	static Error resolve_file_path(const String &p_root, const String &p_path, String &r_path);
	static PackedByteArray build_answer(int p_status_code, const Vector<Pair<String, String>> &p_headers, const String &p_content_type, const PackedByteArray &p_body, bool p_head_only, bool p_keep_alive);

	Error set_header(const String &p_name, const String &p_value);
	Error add_header(const String &p_name, const String &p_value);

	Error send(int p_status_code, const PackedByteArray &p_body = PackedByteArray(), const String &p_content_type = "application/octet-stream");
	Error send_text(int p_status_code, const String &p_text, const String &p_content_type = "text/plain; charset=utf-8");
	Error send_json(int p_status_code, const Variant &p_data);
	Error send_file(int p_status_code, const String &p_path, const String &p_content_type = String());
	bool is_sent() const;
};
