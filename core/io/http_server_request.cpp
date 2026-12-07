/**************************************************************************/
/*  http_server_request.cpp                                               */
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

#include "http_server_request.h"

#include "core/io/json.h"
#include "core/object/class_db.h"
#include "core/templates/local_vector.h"

static uint8_t _hex_value(char32_t p_char) {
	if (p_char >= 'a') {
		return static_cast<uint8_t>(p_char - 'a' + 10);
	}
	if (p_char >= 'A') {
		return static_cast<uint8_t>(p_char - 'A' + 10);
	}
	return static_cast<uint8_t>(p_char - '0');
}

static bool _is_valid_utf8(const uint8_t *p_bytes, int p_size) {
	int i = 0;
	while (i < p_size) {
		const uint8_t lead = p_bytes[i];
		if (lead < 0x80) {
			i++;
			continue;
		}
		int extra = 0;
		uint32_t code_point = 0;
		if ((lead & 0xE0) == 0xC0) {
			extra = 1;
			code_point = lead & 0x1F;
		} else if ((lead & 0xF0) == 0xE0) {
			extra = 2;
			code_point = lead & 0x0F;
		} else if ((lead & 0xF8) == 0xF0) {
			extra = 3;
			code_point = lead & 0x07;
		} else {
			return false;
		}
		for (int k = 1; k <= extra; k++) {
			if (i + k >= p_size || (p_bytes[i + k] & 0xC0) != 0x80) {
				return false;
			}
			code_point = (code_point << 6) | (p_bytes[i + k] & 0x3F);
		}
		const uint32_t minimum[4] = { 0, 0x80, 0x800, 0x10000 };
		if (code_point < minimum[extra] || code_point > 0x10FFFF || (code_point >= 0xD800 && code_point <= 0xDFFF)) {
			return false;
		}
		i += extra + 1;
	}
	return true;
}

bool HTTPServerRequest::decode_percent(const String &p_text, bool p_plus_is_space, String &r_decoded) {
	// Decodes without printing: the text comes from the client, so invalid UTF-8 must not fill the console.
	LocalVector<uint8_t> bytes;
	bytes.reserve(p_text.length());
	for (int i = 0; i < p_text.length(); i++) {
		const char32_t c = p_text[i];
		if (c >= 128) {
			return false;
		}
		if (c == (char32_t)'%' && i + 2 < p_text.length() && is_hex_digit(p_text[i + 1]) && is_hex_digit(p_text[i + 2])) {
			const uint8_t byte = static_cast<uint8_t>((_hex_value(p_text[i + 1]) << 4) | _hex_value(p_text[i + 2]));
			if (byte == 0) {
				return false;
			}
			bytes.push_back(byte);
			i += 2;
		} else if (c == (char32_t)'+' && p_plus_is_space) {
			bytes.push_back(' ');
		} else {
			bytes.push_back(static_cast<uint8_t>(c));
		}
	}
	if (!_is_valid_utf8(bytes.ptr(), bytes.size())) {
		return false;
	}
	r_decoded = String::utf8(reinterpret_cast<const char *>(bytes.ptr()), bytes.size());
	return true;
}

Dictionary HTTPServerRequest::parse_query(const String &p_text) {
	Dictionary result;
	for (const String &pair : p_text.split("&", false)) {
		const int equals = pair.find_char('=');
		const String raw_key = equals < 0 ? pair : pair.substr(0, equals);
		const String raw_value = equals < 0 ? String() : pair.substr(equals + 1);
		// A part that does not decode is kept as received.
		String key = raw_key;
		String value = raw_value;
		decode_percent(raw_key, true, key);
		decode_percent(raw_value, true, value);
		result[key] = value;
	}
	return result;
}

HTTPClient::Method HTTPServerRequest::get_method() const {
	return method;
}

String HTTPServerRequest::get_path() const {
	return path;
}

String HTTPServerRequest::get_query_string() const {
	return query_string;
}

Dictionary HTTPServerRequest::get_query() const {
	return query.duplicate();
}

Dictionary HTTPServerRequest::get_parameters() const {
	return parameters.duplicate();
}

Dictionary HTTPServerRequest::get_headers() const {
	return headers.duplicate();
}

PackedStringArray HTTPServerRequest::get_raw_headers() const {
	return raw_headers;
}

PackedByteArray HTTPServerRequest::get_body() const {
	return body;
}

String HTTPServerRequest::get_remote_address() const {
	return remote_address;
}

int HTTPServerRequest::get_remote_port() const {
	return remote_port;
}

bool HTTPServerRequest::is_secure() const {
	return secure;
}

String HTTPServerRequest::get_header(const String &p_name, const String &p_default) const {
	const String key = p_name.strip_edges().to_lower();
	if (!headers.has(key)) {
		return p_default;
	}
	return headers[key];
}

String HTTPServerRequest::get_text() const {
	// Invalid UTF-8 from the client gives "" instead of console errors.
	if (body.is_empty() || !_is_valid_utf8(body.ptr(), body.size())) {
		return String();
	}
	return String::utf8(reinterpret_cast<const char *>(body.ptr()), body.size());
}

Variant HTTPServerRequest::get_json() const {
	const String text = get_text();
	if (text.is_empty()) {
		return Variant();
	}
	// Parse without printing an error: a client can send anything.
	Ref<JSON> json;
	json.instantiate();
	if (json->parse(text) != OK) {
		return Variant();
	}
	return json->get_data();
}

Dictionary HTTPServerRequest::get_form() const {
	const String content_type = get_header("content-type").get_slicec(';', 0).strip_edges().to_lower();
	ERR_FAIL_COND_V_MSG(content_type != "application/x-www-form-urlencoded", Dictionary(),
			vformat("Only \"application/x-www-form-urlencoded\" bodies can be read as a form, the request has \"%s\".", content_type));
	return parse_query(get_text());
}

void HTTPServerRequest::_bind_methods() {
	ClassDB::bind_method(D_METHOD("get_method"), &HTTPServerRequest::get_method);
	ClassDB::bind_method(D_METHOD("get_path"), &HTTPServerRequest::get_path);
	ClassDB::bind_method(D_METHOD("get_query_string"), &HTTPServerRequest::get_query_string);
	ClassDB::bind_method(D_METHOD("get_query"), &HTTPServerRequest::get_query);
	ClassDB::bind_method(D_METHOD("get_parameters"), &HTTPServerRequest::get_parameters);
	ClassDB::bind_method(D_METHOD("get_headers"), &HTTPServerRequest::get_headers);
	ClassDB::bind_method(D_METHOD("get_raw_headers"), &HTTPServerRequest::get_raw_headers);
	ClassDB::bind_method(D_METHOD("get_body"), &HTTPServerRequest::get_body);
	ClassDB::bind_method(D_METHOD("get_remote_address"), &HTTPServerRequest::get_remote_address);
	ClassDB::bind_method(D_METHOD("get_remote_port"), &HTTPServerRequest::get_remote_port);
	ClassDB::bind_method(D_METHOD("is_secure"), &HTTPServerRequest::is_secure);

	ClassDB::bind_method(D_METHOD("get_header", "name", "default"), &HTTPServerRequest::get_header, DEFVAL(String()));
	ClassDB::bind_method(D_METHOD("get_text"), &HTTPServerRequest::get_text);
	ClassDB::bind_method(D_METHOD("get_json"), &HTTPServerRequest::get_json);
	ClassDB::bind_method(D_METHOD("get_form"), &HTTPServerRequest::get_form);

	ADD_PROPERTY(PropertyInfo(Variant::INT, "method", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE | PROPERTY_USAGE_CLASS_IS_ENUM, "HTTPClient.Method"), "", "get_method");
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "path", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "", "get_path");
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "query_string", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "", "get_query_string");
	ADD_PROPERTY(PropertyInfo(Variant::DICTIONARY, "query", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "", "get_query");
	ADD_PROPERTY(PropertyInfo(Variant::DICTIONARY, "parameters", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "", "get_parameters");
	ADD_PROPERTY(PropertyInfo(Variant::DICTIONARY, "headers", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "", "get_headers");
	ADD_PROPERTY(PropertyInfo(Variant::PACKED_STRING_ARRAY, "raw_headers", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "", "get_raw_headers");
	ADD_PROPERTY(PropertyInfo(Variant::PACKED_BYTE_ARRAY, "body", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "", "get_body");
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "remote_address", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "", "get_remote_address");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "remote_port", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "", "get_remote_port");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "secure", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "", "is_secure");
}
