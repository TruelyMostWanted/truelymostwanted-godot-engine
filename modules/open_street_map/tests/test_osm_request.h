/**************************************************************************/
/*  test_osm_request.h                                                    */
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

#include "../osm_request.h"

#include "core/io/file_access.h"
#include "core/object/callable_mp.h"
#include "core/os/os.h"
#include "scene/main/load_request.h"
#include "scene/main/scene_tree.h"
#include "tests/test_macros.h"
#include "tests/test_tools.h"
#include "tests/test_utils.h"

#ifdef TOOLS_ENABLED
#include "../editor/resource_importer_osm.h"

#include "core/io/resource_loader.h"
#endif // TOOLS_ENABLED

namespace TestOSMRequest {

// A street from the west to the east, with this many points.
static String _write_street(const String &p_name, int p_points, bool p_broken = false) {
	String nodes = "<osm version=\"0.6\">\n";
	String way = "<way id=\"1\">";
	for (int i = 1; i <= p_points; i++) {
		nodes += vformat("<node id=\"%d\" lat=\"47.1\" lon=\"%s\"/>\n", i, String::num(9.0 + i * 0.00001, 6));
		way += vformat("<nd ref=\"%d\"/>", i);
	}
	const String path = TestUtils::get_temp_path(p_name);
	Ref<FileAccess> file = FileAccess::open(path, FileAccess::WRITE);
	REQUIRE(file.is_valid());
	file->store_string(nodes + way + (p_broken ? "" : "<tag k=\"highway\" v=\"primary\"/></way>\n</osm>\n"));
	return path;
}

static Ref<OpenStreetMap> _read_old_map() {
	const Ref<OpenStreetMap> map = OSMDeserializer::deserialize_from_file(_write_street("old_street.osm", 3));
	REQUIRE(map.is_valid());
	REQUIRE(map->get_feature_points(0).size() == 3);
	return map;
}

// What the signals of one request said.
struct Recorder {
	static inline LocalVector<float> ratios;
	static inline int finished = 0;
	static inline int failed = 0;
	static inline int map_changed = 0;
	static inline bool changed_before_finished = false;
	static inline LoadRequest *request = nullptr;

	static void add_change() { ratios.push_back(request->get_ratio()); }
	static void add_finish() {
		finished++;
		changed_before_finished = map_changed == 1;
	}
	static void add_failure(int p_error) { failed++; }
	static void add_map_change() { map_changed++; }

	static void watch(const Ref<LoadRequest> &p_request, const Ref<OpenStreetMap> &p_map) {
		ratios.clear();
		finished = 0;
		failed = 0;
		map_changed = 0;
		changed_before_finished = false;
		request = p_request.ptr();
		p_request->connect("changed", callable_mp_static(&Recorder::add_change));
		p_request->connect("finished", callable_mp_static(&Recorder::add_finish));
		p_request->connect("failed", callable_mp_static(&Recorder::add_failure));
		if (p_map.is_valid()) {
			p_map->connect_changed(callable_mp_static(&Recorder::add_map_change));
		}
	}
};

// Lets frames pass until the request is done, and some more for what comes after it.
static int _wait(const Ref<LoadRequest> &p_request, int p_more = 5) {
	int frames = 0;
	while (p_request->is_running() && frames < 20000) {
		SceneTree::get_singleton()->process(0.001);
		OS::get_singleton()->delay_usec(500);
		frames++;
	}
	for (int i = 0; i < p_more; i++) {
		SceneTree::get_singleton()->process(0.001);
		OS::get_singleton()->delay_usec(500);
	}
	return frames;
}

TEST_CASE("[SceneTree][OpenStreetMap][OSMDeserializer] REQ-21: a request fills the map in the background") {
	const String path = _write_street("request.osm", 20000);
	// On a thread, and between the frames as on the web.
	for (const bool on_thread : { true, false }) {
		const Ref<OpenStreetMap> map = _read_old_map();
		const Ref<LoadRequest> request = OSMRequest::start(path, map, Ref<OSMOptions>(), on_thread);
		REQUIRE(request.is_valid());
		CHECK(request->is_running());
		CHECK(map->get_feature_points(0).size() == 3); // The old map stays until the new one is ready.
		Recorder::watch(request, map);
		const int frames = _wait(request);
		if (!on_thread) {
			CHECK(frames > 1);
		}
		CHECK(request->is_finished());
		CHECK(Recorder::finished == 1);
		CHECK(Recorder::failed == 0);
		CHECK(Recorder::map_changed == 1);
		CHECK(Recorder::changed_before_finished);
		REQUIRE(request->get_result().is_valid());
		CHECK(request->get_result()->is_ok());
		CHECK(request->get_result()->get_value() == Variant(map));
		CHECK(map->get_feature_points(0).size() == 20000);

		REQUIRE(Recorder::ratios.size() > 1);
		for (uint32_t i = 1; i < Recorder::ratios.size(); i++) {
			CHECK(Recorder::ratios[i] >= Recorder::ratios[i - 1]);
		}
		CHECK(Recorder::ratios[Recorder::ratios.size() - 1] == 1.0f);
		if (!on_thread) {
			CHECK(Recorder::ratios[0] < 1.0f);
		}
	}
}

TEST_CASE("[SceneTree][OpenStreetMap][OSMDeserializer] REQ-18: a canceled or broken request keeps the old map") {
	const String path = _write_street("cancel.osm", 20000);
	const String broken = _write_street("broken.osm", 20000, true);
	ErrorDetector detector;
	for (const bool on_thread : { true, false }) {
		const Ref<OpenStreetMap> map = _read_old_map();
		Ref<LoadRequest> request = OSMRequest::start(path, map, Ref<OSMOptions>(), on_thread);
		Recorder::watch(request, map);
		SceneTree::get_singleton()->process(0.001);
		request->cancel();
		_wait(request, 200);
		CHECK(request->get_state() == LoadRequest::STATE_CANCELED);
		CHECK(Recorder::finished == 0);
		CHECK(Recorder::map_changed == 0);
		CHECK(map->get_feature_points(0).size() == 3);

		request = OSMRequest::start(broken, map, Ref<OSMOptions>(), on_thread);
		map->disconnect_changed(callable_mp_static(&Recorder::add_map_change));
		Recorder::watch(request, map);
		_wait(request);
		CHECK(request->get_state() == LoadRequest::STATE_FAILED);
		CHECK(request->get_error() == ERR_FILE_CORRUPT);
		CHECK(Recorder::failed == 1);
		CHECK(Recorder::map_changed == 0);
		REQUIRE(request->get_result().is_valid());
		CHECK(request->get_result()->get_error_message().contains("broken.osm"));
		CHECK(map->get_feature_points(0).size() == 3);
	}
	CHECK_FALSE(detector.has_error);
}

TEST_CASE("[SceneTree][OpenStreetMap][OSMDeserializer] A request without a target or with wrong options fails") {
	const String path = _write_street("wrong_request.osm", 3);
	Ref<LoadRequest> request = OSMDeserializer::request_deserialize_from_file_into(path, Ref<OpenStreetMap>());
	REQUIRE(request.is_valid());
	Recorder::watch(request, Ref<OpenStreetMap>());
	_wait(request);
	CHECK(Recorder::failed == 1);
	CHECK(request->get_error() == ERR_INVALID_PARAMETER);

	Ref<OSMOptions> options;
	options.instantiate();
	options->set_max_points(0);
	const Ref<OpenStreetMap> map = _read_old_map();
	request = OSMDeserializer::request_deserialize_from_file_into(path, map, options);
	options->set_max_points(10); // Too late, the request has a copy.
	_wait(request);
	CHECK(request->get_error() == ERR_INVALID_PARAMETER);
	CHECK(request->get_result()->get_error_variable() == "max_points");
}

#ifdef TOOLS_ENABLED
TEST_CASE("[OpenStreetMap][ResourceImporterOSM] REQ-1: a file of the project becomes a map") {
	Ref<ResourceImporterOSM> importer;
	importer.instantiate();
	List<String> extensions;
	importer->get_recognized_extensions(&extensions);
	CHECK(extensions.size() == 2);
	CHECK(extensions.find("osm") != nullptr);
	CHECK(extensions.find("pbf") != nullptr);
	CHECK(importer->get_resource_type() == "OpenStreetMap");

	List<ResourceImporter::ImportOption> list;
	importer->get_import_options(String(), &list);
	HashMap<StringName, Variant> options;
	for (const ResourceImporter::ImportOption &option : list) {
		options[option.option.name] = option.default_value;
	}
	CHECK(options.size() == 4);
	CHECK(options["center_latitude"] == Variant(0.0));
	CHECK(options["center_longitude"] == Variant(0.0));
	CHECK(options["size"] == Variant(Vector2()));
	CHECK(options["max_points"] == Variant(2000000));

	const String path = _write_street("import.osm", 50);
	const String saved = TestUtils::get_temp_path("import_result");
	REQUIRE(importer->import(ResourceUID::INVALID_ID, path, saved, options, nullptr) == OK);
	const Ref<OpenStreetMap> map = ResourceLoader::load(saved + ".res", "OpenStreetMap", ResourceFormatLoader::CACHE_MODE_IGNORE);
	REQUIRE(map.is_valid());
	REQUIRE(map->get_feature_count() == 1);
	CHECK(map->get_feature_points(0).size() == 50);
	CHECK(map->get_feature_tags(0)["highway"] == Variant("primary"));
	CHECK(map->get_attribution().contains("OpenStreetMap"));

	ERR_PRINT_OFF;
	options["max_points"] = 10;
	CHECK(importer->import(ResourceUID::INVALID_ID, path, saved, options, nullptr) == ERR_OUT_OF_MEMORY);
	options["center_latitude"] = 200.0;
	CHECK(importer->import(ResourceUID::INVALID_ID, path, saved, options, nullptr) == ERR_INVALID_PARAMETER);
	ERR_PRINT_ON;
}
#endif // TOOLS_ENABLED

} // namespace TestOSMRequest
