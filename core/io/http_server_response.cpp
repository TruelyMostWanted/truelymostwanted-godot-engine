/**************************************************************************/
/*  http_server_response.cpp                                              */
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

#include "http_server_response.h"

#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/json.h"
#include "core/object/class_db.h"

String HTTPServerResponse::get_status_text(int p_status_code) {
	switch (p_status_code) {
		case 100:
			return "Continue";
		case 200:
			return "OK";
		case 201:
			return "Created";
		case 202:
			return "Accepted";
		case 204:
			return "No Content";
		case 206:
			return "Partial Content";
		case 301:
			return "Moved Permanently";
		case 302:
			return "Found";
		case 303:
			return "See Other";
		case 304:
			return "Not Modified";
		case 307:
			return "Temporary Redirect";
		case 308:
			return "Permanent Redirect";
		case 400:
			return "Bad Request";
		case 401:
			return "Unauthorized";
		case 403:
			return "Forbidden";
		case 404:
			return "Not Found";
		case 405:
			return "Method Not Allowed";
		case 406:
			return "Not Acceptable";
		case 408:
			return "Request Timeout";
		case 409:
			return "Conflict";
		case 410:
			return "Gone";
		case 411:
			return "Length Required";
		case 413:
			return "Content Too Large";
		case 415:
			return "Unsupported Media Type";
		case 422:
			return "Unprocessable Content";
		case 429:
			return "Too Many Requests";
		case 431:
			return "Request Header Fields Too Large";
		case 500:
			return "Internal Server Error";
		case 501:
			return "Not Implemented";
		case 502:
			return "Bad Gateway";
		case 503:
			return "Service Unavailable";
		case 504:
			return "Gateway Timeout";
		case 505:
			return "HTTP Version Not Supported";
		default:
			// The reason phrase may be empty (RFC 9112, section 4).
			return String();
	}
}

String HTTPServerResponse::_build_head(int p_status_code, const Vector<Pair<String, String>> &p_headers, const String &p_content_type, int64_t p_content_length, bool p_keep_alive) {
	String text = vformat("HTTP/1.1 %d %s\r\n", p_status_code, get_status_text(p_status_code));
	if (!p_content_type.is_empty()) {
		text += "Content-Type: " + p_content_type + "\r\n";
	}
	for (const Pair<String, String> &header : p_headers) {
		const String name = header.first.to_lower();
		if (name == "content-length" || name == "connection" || name == "transfer-encoding") {
			continue;
		}
		if (name == "content-type" && !p_content_type.is_empty()) {
			continue;
		}
		text += header.first + ": " + header.second + "\r\n";
	}
	// HEAD keeps the length of the GET body (RFC 9110, section 9.3.2).
	text += "Content-Length: " + itos(p_content_length) + (p_keep_alive ? "\r\nConnection: keep-alive\r\n\r\n" : "\r\nConnection: close\r\n\r\n");
	return text;
}

PackedByteArray HTTPServerResponse::build_answer(int p_status_code, const Vector<Pair<String, String>> &p_headers, const String &p_content_type, const PackedByteArray &p_body, bool p_head_only, bool p_keep_alive) {
	const CharString utf8 = _build_head(p_status_code, p_headers, p_content_type, p_body.size(), p_keep_alive).utf8();
	const int body_size = p_head_only ? 0 : p_body.size();
	PackedByteArray answer;
	answer.resize(utf8.length() + body_size);
	uint8_t *write = answer.ptrw();
	memcpy(write, utf8.get_data(), utf8.length());
	if (body_size > 0) {
		memcpy(write + utf8.length(), p_body.ptr(), body_size);
	}
	return answer;
}

bool HTTPServerResponse::is_token_char(char32_t p_char) {
	// Token characters of RFC 9110, section 5.6.2.
	return is_ascii_alphanumeric_char(p_char) || (p_char != 0 && p_char < 128 && strchr("!#$%&'*+-.^_`|~", static_cast<int>(p_char)) != nullptr);
}

Error HTTPServerResponse::_check_header(const String &p_name, const String &p_value) {
	ERR_FAIL_COND_V_MSG(p_name.is_empty(), ERR_INVALID_PARAMETER, "The header name is empty.");
	for (int i = 0; i < p_name.length(); i++) {
		ERR_FAIL_COND_V_MSG(!is_token_char(p_name[i]), ERR_INVALID_PARAMETER, vformat("The header name \"%s\" has an invalid character.", p_name));
	}
	ERR_FAIL_COND_V_MSG(p_value.contains_char('\r') || p_value.contains_char('\n') || p_value.contains_char(0), ERR_INVALID_PARAMETER,
			vformat("The value of the header \"%s\" contains a line break or NUL.", p_name));
	return OK;
}

Error HTTPServerResponse::set_header(const String &p_name, const String &p_value) {
	ERR_FAIL_COND_V_MSG(sent, pick_specific_error(ERR_ALREADY_DONE, ERR_ALREADY_IN_USE), "The response was already sent.");
	const Error err = _check_header(p_name, p_value);
	if (err != OK) {
		return err;
	}
	for (int i = headers.size() - 1; i >= 0; i--) {
		if (headers[i].first.nocasecmp_to(p_name) == 0) {
			headers.remove_at(i);
		}
	}
	headers.push_back(Pair<String, String>(p_name, p_value));
	return OK;
}

Error HTTPServerResponse::add_header(const String &p_name, const String &p_value) {
	ERR_FAIL_COND_V_MSG(sent, pick_specific_error(ERR_ALREADY_DONE, ERR_ALREADY_IN_USE), "The response was already sent.");
	const Error err = _check_header(p_name, p_value);
	if (err != OK) {
		return err;
	}
	headers.push_back(Pair<String, String>(p_name, p_value));
	return OK;
}

Error HTTPServerResponse::_check_sendable(int p_status_code) const {
	if (sent) {
		return pick_specific_error(ERR_ALREADY_DONE, ERR_UNAVAILABLE);
	}
	// After `stop()`, a closed peer, or a server answer (408, 500) that closed the connection.
	if (connection.is_null() || connection->state == HTTPServerConnection::CLOSED) {
		return pick_specific_error(ERR_CLOSED, ERR_UNAVAILABLE);
	}
	// The server answers itself (408, 500), or did and the connection moved on to a later request (keep-alive).
	if (connection->state != HTTPServerConnection::HANDLING || connection->request_count != request_number) {
		return ERR_UNAVAILABLE;
	}
	ERR_FAIL_COND_V_MSG(p_status_code < 200 || p_status_code > 599, ERR_INVALID_PARAMETER, vformat("The status code %d is not between 200 and 599.", p_status_code));
	return OK;
}

Error HTTPServerResponse::send(int p_status_code, const PackedByteArray &p_body, const String &p_content_type) {
	const Error err = _check_sendable(p_status_code);
	if (err != OK) {
		return err;
	}
	ERR_FAIL_COND_V_MSG(p_content_type.contains_char('\r') || p_content_type.contains_char('\n'), ERR_INVALID_PARAMETER, "The content type contains a line break.");

	// Only queue: the server's poll writes the bytes.
	connection->queue(build_answer(p_status_code, headers, p_content_type, p_body, head_only, connection->keep_alive));
	connection->start_writing();
	sent = true;
	return OK;
}

String HTTPServerResponse::get_content_type_for_path(const String &p_path) {
	static const char *const TYPES[][2] = {
		{ "html", "text/html; charset=utf-8" },
		{ "htm", "text/html; charset=utf-8" },
		{ "css", "text/css; charset=utf-8" },
		{ "js", "text/javascript; charset=utf-8" },
		{ "mjs", "text/javascript; charset=utf-8" },
		{ "json", "application/json" },
		{ "txt", "text/plain; charset=utf-8" },
		{ "md", "text/markdown; charset=utf-8" },
		{ "csv", "text/csv; charset=utf-8" },
		{ "xml", "application/xml" },
		{ "svg", "image/svg+xml" },
		{ "png", "image/png" },
		{ "jpg", "image/jpeg" },
		{ "jpeg", "image/jpeg" },
		{ "gif", "image/gif" },
		{ "webp", "image/webp" },
		{ "ico", "image/x-icon" },
		{ "wasm", "application/wasm" },
		{ "pdf", "application/pdf" },
		{ "zip", "application/zip" },
		{ "ogg", "audio/ogg" },
		{ "mp3", "audio/mpeg" },
		{ "wav", "audio/wav" },
		{ "aif", "audio/aiff" },
		{ "aiff", "audio/aiff" },
		{ "aifc", "audio/aiff" },
		{ "mp4", "video/mp4" },
		{ "webm", "video/webm" },
		{ "ttf", "font/ttf" },
		{ "otf", "font/otf" },
		{ "woff", "font/woff" },
		{ "woff2", "font/woff2" },
	};
	const String extension = p_path.get_extension().to_lower();
	for (const auto &type : TYPES) {
		if (extension == type[0]) {
			return type[1];
		}
	}
	return "application/octet-stream";
}

Error HTTPServerResponse::resolve_file_path(const String &p_root, const String &p_path, String &r_path) {
	// No other scheme or drive (":"), no Windows separator, nothing absolute, no "..".
	if (p_root.is_empty() || p_path.is_empty() || p_path.begins_with("/") || p_path.contains_char(':') || p_path.contains_char('\\') || p_path.contains_char(0)) {
		return ERR_FILE_BAD_PATH;
	}
	for (const String &segment : p_path.split("/")) {
		if (segment == "..") {
			return ERR_FILE_BAD_PATH;
		}
	}
	const String prefix = p_root.ends_with("/") ? p_root : p_root + "/";
	const String path = (prefix + p_path).simplify_path();
	if (!path.begins_with(prefix) || path.length() == prefix.length()) {
		return ERR_FILE_BAD_PATH;
	}
	r_path = path;
	return OK;
}

Error HTTPServerResponse::send_file(int p_status_code, const String &p_path, const String &p_content_type) {
	Error err = _check_sendable(p_status_code);
	if (err != OK) {
		return err;
	}
	ERR_FAIL_COND_V_MSG(p_content_type.contains_char('\r') || p_content_type.contains_char('\n'), ERR_INVALID_PARAMETER, "The content type contains a line break.");

	// The path comes from the client: nothing is printed for a bad or missing one.
	String path;
	Ref<FileAccess> file;
	if (file_root.is_empty()) {
		err = ERR_UNCONFIGURED;
	} else {
		err = resolve_file_path(file_root, p_path, path);
	}
	if (err == OK && DirAccess::dir_exists_absolute(path)) {
		err = ERR_FILE_NOT_FOUND;
	}
	if (err == OK) {
		file = FileAccess::open(path, FileAccess::READ, &err);
		if (file.is_null() && err == OK) {
			err = ERR_FILE_CANT_OPEN;
		}
	}
	if (err != OK) {
		// Always an answer: 404 without the game's headers and without a hint why.
		const CharString text = String("404 Not Found\n").utf8();
		PackedByteArray body;
		body.resize(text.length());
		memcpy(body.ptrw(), text.get_data(), text.length());
		connection->queue(build_answer(404, Vector<Pair<String, String>>(), "text/plain; charset=utf-8", body, head_only, connection->keep_alive));
		connection->start_writing();
		sent = true;
		return err;
	}

	const uint64_t length = file->get_length();
	const String content_type = p_content_type.is_empty() ? get_content_type_for_path(path) : p_content_type;
	const CharString head = _build_head(p_status_code, headers, content_type, length, connection->keep_alive).utf8();
	PackedByteArray head_bytes;
	head_bytes.resize(head.length());
	memcpy(head_bytes.ptrw(), head.get_data(), head.length());
	connection->queue(head_bytes);
	if (!head_only && length > 0) {
		connection->file = file;
		connection->file_left = length;
	}
	connection->start_writing();
	sent = true;
	return OK;
}

Error HTTPServerResponse::send_text(int p_status_code, const String &p_text, const String &p_content_type) {
	const CharString utf8 = p_text.utf8();
	PackedByteArray bytes;
	bytes.resize(utf8.length());
	if (utf8.length() > 0) {
		memcpy(bytes.ptrw(), utf8.get_data(), utf8.length());
	}
	return send(p_status_code, bytes, p_content_type);
}

Error HTTPServerResponse::send_json(int p_status_code, const Variant &p_data) {
	return send_text(p_status_code, JSON::stringify(p_data), "application/json");
}

bool HTTPServerResponse::is_sent() const {
	return sent;
}

void HTTPServerResponse::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_header", "name", "value"), &HTTPServerResponse::set_header);
	ClassDB::bind_method(D_METHOD("add_header", "name", "value"), &HTTPServerResponse::add_header);
	ClassDB::bind_method(D_METHOD("send", "status_code", "body", "content_type"), &HTTPServerResponse::send, DEFVAL(PackedByteArray()), DEFVAL("application/octet-stream"));
	ClassDB::bind_method(D_METHOD("send_text", "status_code", "text", "content_type"), &HTTPServerResponse::send_text, DEFVAL("text/plain; charset=utf-8"));
	ClassDB::bind_method(D_METHOD("send_json", "status_code", "data"), &HTTPServerResponse::send_json);
	ClassDB::bind_method(D_METHOD("send_file", "status_code", "path", "content_type"), &HTTPServerResponse::send_file, DEFVAL(String()));
	ClassDB::bind_method(D_METHOD("is_sent"), &HTTPServerResponse::is_sent);
}
