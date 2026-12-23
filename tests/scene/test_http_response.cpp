/**************************************************************************/
/*  test_http_response.cpp                                                */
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

TEST_FORCE_LINK(test_http_response)

#include "core/io/file_access.h"
#include "core/io/resource_loader.h"
#include "core/io/resource_saver.h"
#include "core/object/class_db.h"
#include "scene/main/http_response.h"
#include "scene/resources/http_request_target.h"
#include "tests/signal_watcher.h"
#include "tests/test_utils.h"

namespace TestHTTPResponse {

static PackedByteArray http_response_bytes(std::initializer_list<uint8_t> p_bytes) {
	PackedByteArray bytes;
	for (const uint8_t byte : p_bytes) {
		bytes.push_back(byte);
	}
	return bytes;
}

static PackedByteArray http_response_fill(int64_t p_size) {
	PackedByteArray bytes;
	bytes.resize(p_size);
	bytes.fill('a');
	return bytes;
}

static Ref<HTTPResponse> http_response_reload(const Ref<HTTPResponse> &p_response, const String &p_extension) {
	const String path = TestUtils::get_temp_path("http_response." + p_extension);
	REQUIRE(ResourceSaver::save(p_response, path) == OK);
	Ref<HTTPResponse> loaded = ResourceLoader::load(path, "", ResourceFormatLoader::CACHE_MODE_IGNORE);
	REQUIRE(loaded.is_valid());
	return loaded;
}

static String http_response_file(const Ref<HTTPResponse> &p_response) {
	const String path = TestUtils::get_temp_path("http_response.tres");
	REQUIRE(ResourceSaver::save(p_response, path) == OK);
	return FileAccess::get_file_as_string(path);
}

// `raw_headers = ` contains `headers = `, so only the start of a line counts.
static bool http_response_has_line(const String &p_file, const String &p_start) {
	for (const String &line : p_file.split("\n")) {
		if (line.begins_with(p_start)) {
			return true;
		}
	}
	return false;
}

static PropertyInfo http_response_property(const Ref<HTTPResponse> &p_response, const String &p_name, int *r_index = nullptr) {
	List<PropertyInfo> properties;
	p_response->get_property_list(&properties);
	int index = 0;
	for (const PropertyInfo &property : properties) {
		if (property.name == p_name) {
			if (r_index) {
				*r_index = index;
			}
			return property;
		}
		index++;
	}
	FAIL("Property not found.");
	return PropertyInfo();
}

TEST_CASE("[HTTPResponse] A new response is a success with status 200") {
	Ref<HTTPResponse> response;
	response.instantiate();
	CHECK(ClassDB::is_parent_class("HTTPResponse", "Resource"));
	CHECK(response->get_result() == HTTPRequest::RESULT_SUCCESS);
	CHECK(response->get_status_code() == 200);
	CHECK(response->get_headers().is_empty());
	CHECK(response->get_raw_headers().is_empty());
	CHECK(response->get_body().is_empty());
	CHECK(response->get_text() == "");
	CHECK(response->get_target().is_null());
	CHECK(response->is_success());
}

TEST_CASE("[HTTPResponse] create() keeps the values of the node") {
	Ref<HTTPResponse> failed = HTTPResponse::create(HTTPRequest::RESULT_CANT_CONNECT, 0, PackedStringArray(), PackedByteArray(), Ref<HTTPRequestTarget>());
	CHECK(failed->get_status_code() == 0);
	CHECK(failed->get_result() == HTTPRequest::RESULT_CANT_CONNECT);
	CHECK_FALSE(failed->is_success());

	Ref<HTTPRequestTarget> request;
	request.instantiate();
	const PackedStringArray lines = { "X-A: 1" };
	Ref<HTTPResponse> response = HTTPResponse::create(HTTPRequest::RESULT_SUCCESS, 204, lines, PackedByteArray(), request);
	CHECK(response->get_status_code() == 204);
	CHECK(response->get_target() == request);
	CHECK(response->get_raw_headers() == lines);
	CHECK(response->get_header("x-a") == "1");
}

TEST_CASE("[HTTPResponse] Save and load keep result, status, headers and body") {
	const PackedStringArray lines = { "Content-Type: application/json", "Set-Cookie: a=1", "set-cookie: b=2" };
	const PackedByteArray bytes = String("{\"ok\":true}").to_utf8_buffer();
	Ref<HTTPResponse> response = HTTPResponse::create(HTTPRequest::RESULT_SUCCESS, 201, lines, bytes, Ref<HTTPRequestTarget>());

	for (const String extension : { "tres", "res" }) {
		CAPTURE(extension);
		Ref<HTTPResponse> loaded = http_response_reload(response, extension);
		CHECK(loaded->get_result() == HTTPRequest::RESULT_SUCCESS);
		CHECK(loaded->get_status_code() == 201);
		CHECK(loaded->get_raw_headers() == lines);
		CHECK(loaded->get_headers().size() == 2);
		CHECK(loaded->get_header("Set-Cookie") == "a=1, b=2");
		CHECK(loaded->get_body() == bytes);
	}
}

TEST_CASE("[HTTPResponse] Bodies come back byte for byte") {
	const Vector<PackedByteArray> bodies = {
		String("{\"players\": []}").to_utf8_buffer(),
		PackedByteArray(),
		http_response_bytes({ 137, 80, 78, 71, 13, 10, 26, 10 }),
		http_response_bytes({ 0xFF, 0xFE, 0x41 }),
		http_response_bytes({ 0x41, 0x00, 0x42 }),
		String("a\r\nb").to_utf8_buffer(),
		http_response_bytes({ 0xEF, 0xBB, 0xBF, 0x61 }),
		String("say \"hi\"\nC:\\temp\\new").to_utf8_buffer(),
		String::utf8("h\xC3\xA9llo \xF0\x9F\x8E\xAE").to_utf8_buffer(),
		// Forms that look like UTF-8 and are none: overlong, surrogate, above U+10FFFF.
		http_response_bytes({ 0xE0, 0x80, 0x80 }),
		http_response_bytes({ 0xED, 0xA0, 0x80 }),
		http_response_bytes({ 0xF0, 0x80, 0x80, 0x80 }),
		http_response_bytes({ 0xF4, 0x90, 0x80, 0x80 }),
		http_response_fill(65536),
		http_response_fill(65537),
	};
	for (int i = 0; i < bodies.size(); i++) {
		CAPTURE(i);
		Ref<HTTPResponse> response;
		response.instantiate();
		response->set_body(bodies[i]);
		CHECK(http_response_reload(response, "tres")->get_body() == bodies[i]);
		CHECK(http_response_reload(response, "res")->get_body() == bodies[i]);
	}
}

TEST_CASE("[HTTPResponse] A short text body is readable in the file") {
	Ref<HTTPResponse> response;
	response.instantiate();

	SUBCASE("Text") {
		response->set_header("Content-Type", "application/json");
		response->set_text("{\"players\": [{\"name\": \"Ada\", \"score\": 1200}]}");
		const String file = http_response_file(response);
		CHECK(file.begins_with("[gd_resource type=\"HTTPResponse\""));
		CHECK(http_response_has_line(file, "raw_headers = PackedStringArray(\"Content-Type: application/json\")"));
		CHECK(http_response_has_line(file, "text = \"{\\\"players\\\": [{\\\"name\\\": \\\"Ada\\\", \\\"score\\\": 1200}]}\""));
		CHECK_FALSE(http_response_has_line(file, "body ="));
		CHECK_FALSE(http_response_has_line(file, "status_code ="));
		CHECK_FALSE(http_response_has_line(file, "result ="));
		CHECK_FALSE(http_response_has_line(file, "headers ="));
	}

	SUBCASE("Bytes") {
		response->set_status_code(404);
		response->set_header("Content-Type", "image/png");
		response->set_body(http_response_bytes({ 137, 80, 78, 71 }));
		const String file = http_response_file(response);
		CHECK(file.begins_with("[gd_resource type=\"HTTPResponse\""));
		CHECK(http_response_has_line(file, "status_code = 404"));
		CHECK(http_response_has_line(file, "raw_headers = PackedStringArray(\"Content-Type: image/png\")"));
		CHECK(http_response_has_line(file, "body = PackedByteArray(137, 80, 78, 71)"));
		CHECK_FALSE(http_response_has_line(file, "text ="));
	}

	SUBCASE("64 KiB is the limit for text") {
		response->set_body(http_response_fill(65536));
		String file = http_response_file(response);
		CHECK(http_response_has_line(file, "text ="));
		CHECK_FALSE(http_response_has_line(file, "body ="));

		response->set_body(http_response_fill(65537));
		file = http_response_file(response);
		CHECK(http_response_has_line(file, "body ="));
		CHECK_FALSE(http_response_has_line(file, "text ="));
	}

	SUBCASE("A carriage return needs the bytes") {
		response->set_text("a\r\nb");
		const String file = http_response_file(response);
		CHECK(http_response_has_line(file, "body ="));
		CHECK_FALSE(http_response_has_line(file, "text ="));
	}
}

TEST_CASE("[HTTPResponse] Error answers can be written") {
	struct ErrorAnswer {
		HTTPRequest::Result transfer;
		int status;
	};
	const ErrorAnswer answers[] = {
		{ HTTPRequest::RESULT_CANT_CONNECT, 0 },
		{ HTTPRequest::RESULT_TIMEOUT, 0 },
		{ HTTPRequest::RESULT_SUCCESS, 404 },
		{ HTTPRequest::RESULT_SUCCESS, 500 },
	};
	for (const ErrorAnswer &answer : answers) {
		CAPTURE(int(answer.transfer));
		CAPTURE(answer.status);
		Ref<HTTPResponse> response;
		response.instantiate();
		response->set_result(answer.transfer);
		response->set_status_code(answer.status);
		for (const Ref<HTTPResponse> &checked : { response, http_response_reload(response, "tres") }) {
			CHECK_FALSE(checked->is_success());
			CHECK(checked->get_result() == answer.transfer);
			CHECK(checked->get_status_code() == answer.status);
		}
		if (answer.transfer == HTTPRequest::RESULT_TIMEOUT) {
			const String file = http_response_file(response);
			CHECK(http_response_has_line(file, "result = 13"));
			CHECK(http_response_has_line(file, "status_code = 0"));
		}
	}
}

TEST_CASE("[HTTPResponse] The request is never saved or copied") {
	Ref<HTTPRequestTarget> request;
	request.instantiate();
	request->set_url("https://example.com/api");
	Dictionary request_headers;
	request_headers["Authorization"] = "Bearer secret-key";
	request->set_headers(request_headers);
	Ref<HTTPResponse> response = HTTPResponse::create(HTTPRequest::RESULT_SUCCESS, 200, PackedStringArray(), String("ok").to_utf8_buffer(), request);

	const String file = http_response_file(response);
	for (const String word : { "secret-key", "Authorization", "HTTPRequestTarget", "ext_resource", "sub_resource" }) {
		CAPTURE(word);
		CHECK_FALSE(file.contains(word));
	}
	CHECK(http_response_reload(response, "tres")->get_target().is_null());
	CHECK(http_response_reload(response, "res")->get_target().is_null());

	for (const bool deep : { false, true }) {
		Ref<HTTPResponse> copy = response->duplicate(deep);
		REQUIRE(copy.is_valid());
		CHECK(copy->get_target().is_null());
		CHECK(copy->get_text() == "ok");
	}
	CHECK(response->get_target() == request);
	CHECK(ClassDB::get_property_setter("HTTPResponse", "target") == StringName());
}

TEST_CASE("[HTTPResponse] A status outside 0 to 999 gives an error and changes nothing") {
	Ref<HTTPResponse> response;
	response.instantiate();

	ERR_PRINT_OFF;
	response->set_status_code(-1);
	CHECK(response->get_status_code() == 200);
	response->set_status_code(1000);
	CHECK(response->get_status_code() == 200);
	response->set_result(HTTPRequest::Result(-1));
	CHECK(response->get_result() == HTTPRequest::RESULT_SUCCESS);
	response->set_result(HTTPRequest::Result(14));
	CHECK(response->get_result() == HTTPRequest::RESULT_SUCCESS);
	ERR_PRINT_ON;

	response->set_status_code(0);
	CHECK(response->get_status_code() == 0);
	response->set_status_code(999);
	CHECK(response->get_status_code() == 999);
	response->set_result(HTTPRequest::RESULT_TIMEOUT);
	CHECK(int(response->get_result()) == 13);
}

TEST_CASE("[HTTPResponse] Headers stay the same in both lists") {
	Ref<HTTPResponse> response;
	response.instantiate();
	response->set_raw_headers({ "Content-Type: text/plain", "Set-Cookie: a=1", "set-cookie: b=2", "no colon" });
	CHECK(response->get_raw_headers().size() == 4);
	CHECK(response->get_headers().size() == 2);
	CHECK(response->get_header("content-type") == "text/plain");
	CHECK(response->get_header("set-cookie") == "a=1, b=2");

	const PackedStringArray without_cookie = { "Content-Type: text/plain", "no colon" };
	response->remove_header("SET-COOKIE");
	CHECK(response->get_raw_headers() == without_cookie);
	CHECK(response->get_headers().size() == 1);
	response->remove_header("X-Missing");
	CHECK(response->get_raw_headers() == without_cookie);
	CHECK_FALSE(http_response_file(response).containsn("set-cookie"));

	const PackedStringArray with_json = { "no colon", "Content-Type: application/json" };
	response->set_header("Content-Type", "application/json");
	CHECK(response->get_raw_headers() == with_json);
	CHECK(response->get_header("content-type") == "application/json");

	ERR_PRINT_OFF;
	response->set_header("", "a");
	response->set_header("A:B", "a");
	response->set_header("A\nB", "a");
	response->set_header("A\n", "x");
	response->set_header("\r\nA", "x");
	response->set_header(" ", "a");
	response->set_header("Content-Type", "x\r\ny");
	ERR_PRINT_ON;
	CHECK(response->get_raw_headers() == with_json);
	CHECK(response->get_headers().size() == 1);

	response->set_header(" X-Space ", "1");
	CHECK(response->get_raw_headers()[2] == "X-Space: 1");

	// The dictionary is a copy.
	response->get_headers().erase("content-type");
	CHECK(response->get_header("Content-Type") == "application/json");
}

TEST_CASE("[HTTPResponse] set_headers writes the lines anew") {
	Ref<HTTPResponse> response;
	response.instantiate();
	response->set_raw_headers({ "X-Old: 1" });

	Dictionary valid;
	valid["Content-Type"] = "text/plain";
	valid["X-Count"] = 3;
	response->set_headers(valid);
	const PackedStringArray valid_lines = { "Content-Type: text/plain", "X-Count: 3" };
	CHECK(response->get_raw_headers() == valid_lines);
	CHECK(response->get_headers().size() == 2);
	CHECK(response->get_headers()["content-type"] == Variant("text/plain"));
	CHECK(response->get_headers()["x-count"] == Variant("3"));

	Dictionary mixed;
	mixed[""] = "a";
	mixed["A:B"] = "b";
	mixed["C\nD"] = "c";
	mixed["F\n"] = "f";
	mixed["\r\nG"] = "g";
	mixed["E"] = "x\ny";
	mixed["Ok"] = "1";
	ERR_PRINT_OFF;
	response->set_headers(mixed);
	ERR_PRINT_ON;
	const PackedStringArray ok_line = { "Ok: 1" };
	CHECK(response->get_raw_headers() == ok_line);
}

TEST_CASE("[HTTPResponse] text and body are one body") {
	Ref<HTTPResponse> response;
	response.instantiate();
	response->set_text(String::utf8("h\xC3\xA9llo"));
	CHECK(response->get_body() == http_response_bytes({ 0x68, 0xC3, 0xA9, 0x6C, 0x6C, 0x6F }));
	response->set_body(String("abc").to_utf8_buffer());
	CHECK(response->get_text() == "abc");
	response->set_text("");
	CHECK(response->get_body().is_empty());

	const PackedByteArray broken = http_response_bytes({ 0xFF, 0xFE, 0x41 });
	response->set_body(broken);
	ERR_PRINT_OFF;
	const String shown = response->get_text();
	ERR_PRINT_ON;
	CHECK(shown.contains_char(0xFFFD));
	CHECK(shown.ends_with("A"));
	CHECK(response->get_body() == broken);
}

TEST_CASE("[HTTPResponse] Only one body row is shown and saved") {
	Ref<HTTPResponse> response;
	response.instantiate();

	int last_index = -1;
	for (const String name : { "result", "status_code", "headers", "raw_headers", "text", "body", "target" }) {
		CAPTURE(name);
		int index = -1;
		http_response_property(response, name, &index);
		CHECK(index > last_index);
		last_index = index;
	}
	CHECK(http_response_property(response, "result").usage == PROPERTY_USAGE_DEFAULT);
	CHECK(http_response_property(response, "status_code").usage == PROPERTY_USAGE_DEFAULT);
	CHECK(http_response_property(response, "status_code").hint == PROPERTY_HINT_RANGE);
	CHECK(http_response_property(response, "headers").usage == PROPERTY_USAGE_EDITOR);
	CHECK(http_response_property(response, "raw_headers").usage == PROPERTY_USAGE_STORAGE);
	CHECK(http_response_property(response, "text").hint == PROPERTY_HINT_MULTILINE_TEXT);
	CHECK(http_response_property(response, "target").usage == PROPERTY_USAGE_NONE);

	Array one_emission;
	one_emission.push_back(Array());
	SIGNAL_WATCH(*response, "property_list_changed");

	CHECK(http_response_property(response, "text").usage == PROPERTY_USAGE_DEFAULT);
	CHECK(http_response_property(response, "body").usage == PROPERTY_USAGE_NONE);

	response->set_body(http_response_bytes({ 137, 80, 78, 71 }));
	SIGNAL_CHECK("property_list_changed", one_emission);
	CHECK(http_response_property(response, "text").usage == PROPERTY_USAGE_NONE);
	CHECK(http_response_property(response, "body").usage == PROPERTY_USAGE_DEFAULT);

	response->set_text("ok");
	SIGNAL_CHECK("property_list_changed", one_emission);
	CHECK(http_response_property(response, "text").usage == PROPERTY_USAGE_DEFAULT);
	CHECK(http_response_property(response, "body").usage == PROPERTY_USAGE_NONE);

	response->set_text("another text");
	SIGNAL_CHECK_FALSE("property_list_changed");

	response->set_body(http_response_fill(4 * 1024 * 1024));
	SIGNAL_CHECK("property_list_changed", one_emission);
	CHECK(http_response_property(response, "text").usage == PROPERTY_USAGE_NONE);
	CHECK(http_response_property(response, "body").usage == PROPERTY_USAGE_DEFAULT);

	SIGNAL_UNWATCH(*response, "property_list_changed");
}

TEST_CASE("[HTTPResponse] Loading again with CACHE_MODE_REPLACE gives exactly the values of the file") {
	for (const String extension : { "tres", "res" }) {
		CAPTURE(extension);
		const String path = TestUtils::get_temp_path("http_response_replace." + extension);

		Ref<HTTPResponse> old_answer;
		old_answer.instantiate();
		old_answer->set_result(HTTPRequest::RESULT_TIMEOUT);
		old_answer->set_status_code(404);
		old_answer->set_raw_headers({ "X-Old: 1" });
		old_answer->set_body(http_response_bytes({ 137, 80, 78, 71 }));
		REQUIRE(ResourceSaver::save(old_answer, path) == OK);
		Ref<HTTPResponse> cached = ResourceLoader::load(path);
		REQUIRE(cached.is_valid());
		REQUIRE(cached->get_status_code() == 404);

		Ref<HTTPResponse> new_answer;
		new_answer.instantiate();
		REQUIRE(ResourceSaver::save(new_answer, path) == OK);
		Ref<HTTPResponse> loaded = ResourceLoader::load(path, "", ResourceFormatLoader::CACHE_MODE_REPLACE);
		REQUIRE(loaded.is_valid());
		CHECK(loaded == cached);
		CHECK(loaded->get_result() == HTTPRequest::RESULT_SUCCESS);
		CHECK(loaded->get_status_code() == 200);
		CHECK(loaded->get_raw_headers().is_empty());
		CHECK(loaded->get_headers().is_empty());
		CHECK(loaded->get_body().is_empty());
		CHECK(http_response_property(loaded, "text").usage == PROPERTY_USAGE_DEFAULT);
		CHECK(http_response_property(loaded, "body").usage == PROPERTY_USAGE_NONE);
	}
}

TEST_CASE("[HTTPResponse] reset_state() also removes the request") {
	Ref<HTTPRequestTarget> request;
	request.instantiate();
	Ref<HTTPResponse> response = HTTPResponse::create(HTTPRequest::RESULT_SUCCESS, 404, { "X-A: 1" }, String("x").to_utf8_buffer(), request);
	response->reset_state();
	CHECK(response->get_target().is_null());
	CHECK(response->get_status_code() == 200);
	CHECK(response->get_headers().is_empty());
	CHECK(response->get_text() == "");
}

TEST_CASE("[HTTPResponse] Saving a request stays as it is") {
	Ref<HTTPRequestTarget> request;
	request.instantiate();
	request->set_url("https://example.com/api");
	request->set_method(HTTPClient::METHOD_POST);
	Dictionary request_headers;
	request_headers["X-Game"] = "demo";
	request->set_headers(request_headers);
	request->set_body_type(HTTPRequestTarget::BODY_TYPE_TEXT);
	request->set_body_text("hello");
	Ref<HTTPResponse> response = HTTPResponse::create(HTTPRequest::RESULT_SUCCESS, 200, PackedStringArray(), String("ok").to_utf8_buffer(), request);

	for (const String extension : { "tres", "res" }) {
		CAPTURE(extension);
		CHECK(http_response_reload(response, extension)->get_text() == "ok");

		const String path = TestUtils::get_temp_path("http_response_request." + extension);
		REQUIRE(ResourceSaver::save(request, path) == OK);
		Ref<HTTPRequestTarget> loaded = ResourceLoader::load(path, "", ResourceFormatLoader::CACHE_MODE_IGNORE);
		REQUIRE(loaded.is_valid());
		CHECK(loaded->get_url() == "https://example.com/api");
		CHECK(loaded->get_method() == HTTPClient::METHOD_POST);
		CHECK(loaded->get_headers() == request_headers);
		CHECK(loaded->get_body_type() == HTTPRequestTarget::BODY_TYPE_TEXT);
		CHECK(loaded->get_body_text() == "hello");
	}
}

TEST_CASE("[HTTPResponse] changed is sent once for each new value") {
	Ref<HTTPResponse> response;
	response.instantiate();
	Array one_emission;
	one_emission.push_back(Array());
	Dictionary headers;
	headers["X-A"] = "1";
	const PackedByteArray bytes = http_response_bytes({ 137, 80, 78, 71 });
	SIGNAL_WATCH(*response, "changed");

	response->set_result(HTTPRequest::RESULT_TIMEOUT);
	SIGNAL_CHECK("changed", one_emission);
	response->set_result(HTTPRequest::RESULT_TIMEOUT);
	SIGNAL_CHECK_FALSE("changed");

	response->set_status_code(404);
	SIGNAL_CHECK("changed", one_emission);
	response->set_status_code(404);
	SIGNAL_CHECK_FALSE("changed");

	response->set_headers(headers);
	SIGNAL_CHECK("changed", one_emission);
	response->set_headers(headers);
	SIGNAL_CHECK_FALSE("changed");

	response->set_raw_headers({ "X-B: 2" });
	SIGNAL_CHECK("changed", one_emission);
	response->set_raw_headers({ "X-B: 2" });
	SIGNAL_CHECK_FALSE("changed");

	response->set_header("X-C", "3");
	SIGNAL_CHECK("changed", one_emission);
	response->set_header("X-C", "3");
	SIGNAL_CHECK_FALSE("changed");

	response->remove_header("X-Missing");
	SIGNAL_CHECK_FALSE("changed");
	response->remove_header("x-c");
	SIGNAL_CHECK("changed", one_emission);

	response->set_body(bytes);
	SIGNAL_CHECK("changed", one_emission);
	response->set_body(bytes);
	SIGNAL_CHECK_FALSE("changed");

	response->set_text("ok");
	SIGNAL_CHECK("changed", one_emission);
	response->set_text("ok");
	SIGNAL_CHECK_FALSE("changed");

	SIGNAL_UNWATCH(*response, "changed");
}

} // namespace TestHTTPResponse
