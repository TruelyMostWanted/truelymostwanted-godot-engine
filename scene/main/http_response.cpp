/**************************************************************************/
/*  http_response.cpp                                                     */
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

#include "http_response.h"

#include "core/io/json.h"
#include "core/io/text_file.h"
#include "core/object/class_db.h"

Ref<HTTPResponse> HTTPResponse::create(HTTPRequest::Result p_result, int p_status_code, const PackedStringArray &p_headers, const PackedByteArray &p_body, const Ref<HTTPRequestTarget> &p_target) {
	Ref<HTTPResponse> response;
	response.instantiate();
	response->result = p_result;
	response->status_code = p_status_code;
	response->raw_headers = p_headers;
	response->body = p_body;
	response->body_is_text = _is_text(p_body);
	response->target = p_target;

	response->headers = HTTPClient::parse_headers(p_headers);
	return response;
}

bool HTTPResponse::_is_text(const PackedByteArray &p_body) {
	const int64_t size = p_body.size();
	if (size > MAX_TEXT_SIZE) {
		return false;
	}
	const uint8_t *bytes = p_body.ptr();
	// Decoding skips a byte order mark, so the text would not give the same bytes back.
	if (size >= 3 && bytes[0] == 0xEF && bytes[1] == 0xBB && bytes[2] == 0xBF) {
		return false;
	}
	if (!TextFile::is_utf8(bytes, size)) {
		return false;
	}
	for (int64_t i = 0; i < size; i++) {
		const uint8_t c = bytes[i];
		// A text file does not keep a carriage return, and a zero ends the text.
		if (c == '\r' || c == 0) {
			return false;
		}
		// `is_utf8()` lets overlong forms, surrogates and code points above U+10FFFF through. Decoding them prints errors.
		// The next byte exists: `is_utf8()` checked the length of every sequence.
		if ((c == 0xE0 && bytes[i + 1] < 0xA0) || (c == 0xED && bytes[i + 1] > 0x9F) || (c == 0xF0 && bytes[i + 1] < 0x90) || (c == 0xF4 && bytes[i + 1] > 0x8F)) {
			return false;
		}
	}
	return true;
}

bool HTTPResponse::_check_header(const String &p_name, const String &p_value) {
	ERR_FAIL_COND_V_MSG(p_name.strip_edges().is_empty(), false, "The name of a header must not be empty.");
	ERR_FAIL_COND_V_MSG(p_name.contains_char(':') || p_name.contains_char('\r') || p_name.contains_char('\n'), false, vformat("The header name \"%s\" must not contain a colon or a line break.", p_name.c_escape()));
	ERR_FAIL_COND_V_MSG(p_value.contains_char('\r') || p_value.contains_char('\n'), false, vformat("The value of the header \"%s\" must not contain a line break.", p_name));
	return true;
}

bool HTTPResponse::_erase_header_lines(const String &p_name) {
	const String key = p_name.strip_edges().to_lower();
	PackedStringArray kept;
	for (const String &line : raw_headers) {
		const int colon = line.find_char(':');
		// Lines without a name are no headers, as in `HTTPClient::parse_headers()`.
		if (colon < 1 || line.substr(0, colon).strip_edges().to_lower() != key) {
			kept.push_back(line);
		}
	}
	if (kept.size() == raw_headers.size()) {
		return false;
	}
	raw_headers = kept;
	return true;
}

void HTTPResponse::set_result(HTTPRequest::Result p_result) {
	ERR_FAIL_INDEX(int(p_result), int(HTTPRequest::RESULT_TIMEOUT) + 1);
	if (result == p_result) {
		return;
	}
	result = p_result;
	emit_changed();
}

HTTPRequest::Result HTTPResponse::get_result() const {
	return result;
}

void HTTPResponse::set_status_code(int p_status_code) {
	ERR_FAIL_COND_MSG(p_status_code < 0 || p_status_code > 999, vformat("The status code must be between 0 and 999, not %d.", p_status_code));
	if (status_code == p_status_code) {
		return;
	}
	status_code = p_status_code;
	emit_changed();
}

int HTTPResponse::get_status_code() const {
	return status_code;
}

void HTTPResponse::set_headers(const Dictionary &p_headers) {
	PackedStringArray lines;
	for (const KeyValue<Variant, Variant> &kv : p_headers) {
		const String header_name = String(kv.key);
		const String header_value = String(kv.value);
		if (_check_header(header_name, header_value)) {
			lines.push_back(header_name.strip_edges() + ": " + header_value);
		}
	}
	set_raw_headers(lines);
}

Dictionary HTTPResponse::get_headers() const {
	return headers.duplicate();
}

void HTTPResponse::set_raw_headers(const PackedStringArray &p_raw_headers) {
	if (raw_headers == p_raw_headers) {
		return;
	}
	raw_headers = p_raw_headers;
	headers = HTTPClient::parse_headers(raw_headers);
	emit_changed();
}

PackedStringArray HTTPResponse::get_raw_headers() const {
	return raw_headers;
}

void HTTPResponse::set_body(const PackedByteArray &p_body) {
	if (body == p_body) {
		return;
	}
	body = p_body;
	const bool was_text = body_is_text;
	body_is_text = _is_text(body);
	if (body_is_text != was_text) {
		notify_property_list_changed();
	}
	emit_changed();
}

PackedByteArray HTTPResponse::get_body() const {
	return body;
}

Ref<HTTPRequestTarget> HTTPResponse::get_target() const {
	return target;
}

String HTTPResponse::get_header(const String &p_name, const String &p_default) const {
	const String key = p_name.strip_edges().to_lower();
	if (!headers.has(key)) {
		return p_default;
	}
	return headers[key];
}

void HTTPResponse::set_header(const String &p_name, const String &p_value) {
	// Checked before the spaces are removed: `strip_edges()` would hide a line break at the edge.
	if (!_check_header(p_name, p_value)) {
		return;
	}
	const PackedStringArray old_raw_headers = raw_headers;
	_erase_header_lines(p_name);
	raw_headers.push_back(p_name.strip_edges() + ": " + p_value);
	if (raw_headers == old_raw_headers) {
		return;
	}
	headers = HTTPClient::parse_headers(raw_headers);
	emit_changed();
}

void HTTPResponse::remove_header(const String &p_name) {
	if (!_erase_header_lines(p_name)) {
		return;
	}
	headers = HTTPClient::parse_headers(raw_headers);
	emit_changed();
}

void HTTPResponse::set_text(const String &p_text) {
	set_body(p_text.to_utf8_buffer());
}

String HTTPResponse::get_text() const {
	if (body.is_empty()) {
		return String();
	}
	return String::utf8(reinterpret_cast<const char *>(body.ptr()), body.size());
}

Variant HTTPResponse::get_json() const {
	const String text = get_text();
	if (text.is_empty()) {
		return Variant();
	}
	// Parse without printing an error: a non-JSON body is a valid server answer.
	Ref<JSON> json;
	json.instantiate();
	if (json->parse(text) != OK) {
		return Variant();
	}
	return json->get_data();
}

bool HTTPResponse::is_success() const {
	return result == HTTPRequest::RESULT_SUCCESS && status_code >= 200 && status_code < 300;
}

// A file holds no default values, so a cached response must not keep its old ones when it is loaded again.
void HTTPResponse::reset_state() {
	Resource::reset_state();
	target.unref();
	set_result(HTTPRequest::RESULT_SUCCESS);
	set_status_code(200);
	set_raw_headers(PackedStringArray());
	set_body(PackedByteArray());
}

void HTTPResponse::_validate_property(PropertyInfo &p_property) const {
	// `text` and `body` are the same bytes: save and show only one of them.
	if (p_property.name == (body_is_text ? "body" : "text")) {
		p_property.usage = PROPERTY_USAGE_NONE;
	}
}

// A new response shows `text`, so `ClassDB` knows no default for `body` and the inspector would offer no reset.
bool HTTPResponse::_property_can_revert(const StringName &p_name) const {
	return p_name == SNAME("body");
}

bool HTTPResponse::_property_get_revert(const StringName &p_name, Variant &r_property) const {
	if (p_name == SNAME("body")) {
		r_property = PackedByteArray();
		return true;
	}
	return false;
}

void HTTPResponse::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_result", "result"), &HTTPResponse::set_result);
	ClassDB::bind_method(D_METHOD("get_result"), &HTTPResponse::get_result);
	ClassDB::bind_method(D_METHOD("set_status_code", "status_code"), &HTTPResponse::set_status_code);
	ClassDB::bind_method(D_METHOD("get_status_code"), &HTTPResponse::get_status_code);
	ClassDB::bind_method(D_METHOD("set_headers", "headers"), &HTTPResponse::set_headers);
	ClassDB::bind_method(D_METHOD("get_headers"), &HTTPResponse::get_headers);
	ClassDB::bind_method(D_METHOD("set_raw_headers", "raw_headers"), &HTTPResponse::set_raw_headers);
	ClassDB::bind_method(D_METHOD("get_raw_headers"), &HTTPResponse::get_raw_headers);
	ClassDB::bind_method(D_METHOD("set_body", "body"), &HTTPResponse::set_body);
	ClassDB::bind_method(D_METHOD("get_body"), &HTTPResponse::get_body);
	ClassDB::bind_method(D_METHOD("get_target"), &HTTPResponse::get_target);

	ClassDB::bind_method(D_METHOD("get_header", "name", "default"), &HTTPResponse::get_header, DEFVAL(String()));
	ClassDB::bind_method(D_METHOD("set_header", "name", "value"), &HTTPResponse::set_header);
	ClassDB::bind_method(D_METHOD("remove_header", "name"), &HTTPResponse::remove_header);
	ClassDB::bind_method(D_METHOD("set_text", "text"), &HTTPResponse::set_text);
	ClassDB::bind_method(D_METHOD("get_text"), &HTTPResponse::get_text);
	ClassDB::bind_method(D_METHOD("get_json"), &HTTPResponse::get_json);
	ClassDB::bind_method(D_METHOD("is_success"), &HTTPResponse::is_success);

	ADD_PROPERTY(PropertyInfo(Variant::INT, "result", PROPERTY_HINT_ENUM, "Success,Chunked Body Size Mismatch,Can't Connect,Can't Resolve,Connection Error,TLS Handshake Error,No Response,Body Size Limit Exceeded,Body Decompress Failed,Request Failed,Download File Can't Open,Download File Write Error,Redirect Limit Reached,Timeout"), "set_result", "get_result");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "status_code", PROPERTY_HINT_RANGE, "0,999,1"), "set_status_code", "get_status_code");
	ADD_PROPERTY(PropertyInfo(Variant::DICTIONARY, "headers", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_EDITOR), "set_headers", "get_headers");
	ADD_PROPERTY(PropertyInfo(Variant::PACKED_STRING_ARRAY, "raw_headers", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_STORAGE), "set_raw_headers", "get_raw_headers");
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "text", PROPERTY_HINT_MULTILINE_TEXT), "set_text", "get_text");
	ADD_PROPERTY(PropertyInfo(Variant::PACKED_BYTE_ARRAY, "body"), "set_body", "get_body");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "target", PROPERTY_HINT_RESOURCE_TYPE, HTTPRequestTarget::get_class_static(), PROPERTY_USAGE_NONE), "", "get_target");
}
