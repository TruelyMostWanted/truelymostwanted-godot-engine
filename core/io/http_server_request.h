/**************************************************************************/
/*  http_server_request.h                                                 */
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

#include "core/io/http_client.h"
#include "core/object/ref_counted.h"

// One request received by an `HTTPServer`. Read-only for scripts.
class HTTPServerRequest : public RefCounted {
	GDCLASS(HTTPServerRequest, RefCounted);

	friend class HTTPServer;

	HTTPClient::Method method = HTTPClient::METHOD_GET;
	String path;
	String query_string;
	Dictionary query;
	Dictionary parameters;
	Dictionary headers;
	PackedStringArray raw_headers;
	PackedByteArray body;
	String remote_address;
	int remote_port = 0;
	bool secure = false;

protected:
	static void _bind_methods();

public:
	// Percent-decodes `p_text` into UTF-8; false (nothing printed) for NUL, invalid UTF-8 or non-ASCII input.
	static bool decode_percent(const String &p_text, bool p_plus_is_space, String &r_decoded);
	// Splits "a=1&b=2" at "&" and "=", decodes like `uri_decode()`, "+" is a space. The last repeated key wins.
	static Dictionary parse_query(const String &p_text);

	HTTPClient::Method get_method() const;
	String get_path() const;
	String get_query_string() const;
	Dictionary get_query() const;
	Dictionary get_parameters() const;
	Dictionary get_headers() const;
	PackedStringArray get_raw_headers() const;
	PackedByteArray get_body() const;
	String get_remote_address() const;
	int get_remote_port() const;
	bool is_secure() const;

	String get_header(const String &p_name, const String &p_default = String()) const;
	String get_text() const;
	Variant get_json() const;
	Dictionary get_form() const;
};
