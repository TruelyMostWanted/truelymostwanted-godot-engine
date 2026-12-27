/**************************************************************************/
/*  http_response.h                                                       */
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

#include "core/io/resource.h"
#include "scene/main/http_request.h"
#include "scene/resources/http_request_target.h"

// One answer of a server: sent by `HTTPRequest`, loaded from a file or written by hand.
class HTTPResponse : public Resource {
	GDCLASS(HTTPResponse, Resource);

	// Up to this size a text body is saved and shown as `text`.
	static constexpr int64_t MAX_TEXT_SIZE = 64 * 1024;

	HTTPRequest::Result result = HTTPRequest::RESULT_SUCCESS;
	int status_code = 200;
	Dictionary headers;
	PackedStringArray raw_headers;
	PackedByteArray body;
	Ref<HTTPRequestTarget> target;
	bool body_is_text = true; // Decides which of `text` and `body` is saved and shown.

	static bool _is_text(const PackedByteArray &p_body);
	static bool _check_header(const String &p_name, const String &p_value);
	bool _erase_header_lines(const String &p_name);

protected:
	void _validate_property(PropertyInfo &p_property) const;
	bool _property_can_revert(const StringName &p_name) const;
	bool _property_get_revert(const StringName &p_name, Variant &r_property) const;
	static void _bind_methods();

public:
	static Ref<HTTPResponse> create(HTTPRequest::Result p_result, int p_status_code, const PackedStringArray &p_headers, const PackedByteArray &p_body, const Ref<HTTPRequestTarget> &p_target);

	void set_result(HTTPRequest::Result p_result);
	HTTPRequest::Result get_result() const;
	void set_status_code(int p_status_code);
	int get_status_code() const;
	void set_headers(const Dictionary &p_headers);
	Dictionary get_headers() const;
	void set_raw_headers(const PackedStringArray &p_raw_headers);
	PackedStringArray get_raw_headers() const;
	void set_body(const PackedByteArray &p_body);
	PackedByteArray get_body() const;
	Ref<HTTPRequestTarget> get_target() const;

	String get_header(const String &p_name, const String &p_default = String()) const;
	void set_header(const String &p_name, const String &p_value);
	void remove_header(const String &p_name);
	void set_text(const String &p_text);
	String get_text() const;
	Variant get_json() const;
	bool is_success() const;

	virtual void reset_state() override;
};
