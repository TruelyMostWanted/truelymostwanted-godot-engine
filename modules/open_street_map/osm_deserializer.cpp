/**************************************************************************/
/*  osm_deserializer.cpp                                                  */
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

#include "osm_deserializer.h"

#include "osm_map_builder.h"
#include "osm_pbf_source.h"
#include "osm_request.h"
#include "osm_xml_source.h"

#include "core/io/file_access.h"
#include "core/object/class_db.h"

static constexpr const char32_t *ATTRIBUTION = U"© OpenStreetMap contributors, openstreetmap.org/copyright";

void OSMDeserializer::Job::_fail(Error p_error, const String &p_message, int p_line, const String &p_variable) {
	failure = DataResult::create(Variant(), p_error, vformat("%s: %s", path, p_message), p_line, 0, p_variable);
}

bool OSMDeserializer::Job::step(uint64_t p_max_usec) {
	if (failure.is_valid()) {
		return false;
	}
	const bool more = builder->step(p_max_usec);
	if (builder->get_error() != OK) {
		_fail(builder->get_error(), builder->get_error_message(), builder->get_error_line());
	}
	return more;
}

float OSMDeserializer::Job::get_progress() const {
	return builder ? builder->get_progress() : 0.0f;
}

Ref<DataResult> OSMDeserializer::Job::finish(const Ref<OpenStreetMap> &p_target) {
	p_target->fill(builder->get_data(), String(ATTRIBUTION));
	PackedStringArray warnings;
	const String warning = builder->get_warning();
	if (!warning.is_empty()) {
		warnings.push_back(vformat("%s: %s", path, warning));
	}
	return DataResult::create(p_target, OK, String(), 0, 0, String(), warnings);
}

OSMDeserializer::Job::Job(const String &p_path, const Ref<OSMOptions> &p_options) :
		path(p_path) {
	OSMMapBuilder::Options options;
	if (p_options.is_valid()) {
		String property;
		const String problem = p_options->get_problem(property);
		if (!problem.is_empty()) {
			_fail(ERR_INVALID_PARAMETER, problem, 0, property);
			return;
		}
		options.center_latitude = p_options->get_center_latitude();
		options.center_longitude = p_options->get_center_longitude();
		options.size = p_options->get_size();
		options.max_points = p_options->get_max_points();
	}
	if (!FileAccess::exists(p_path)) {
		_fail(ERR_FILE_NOT_FOUND, "The file does not exist.");
		return;
	}
	Error error = OK;
	Ref<FileAccess> file = FileAccess::open(p_path, FileAccess::READ, &error);
	if (file.is_null()) {
		_fail(error, "The file cannot be opened.");
		return;
	}
	// The content decides, not the ending.
	if (OSMXMLSource::is_xml(file)) {
		source = memnew(OSMXMLSource);
	} else if (OSMPBFSource::is_pbf(file)) {
		source = memnew(OSMPBFSource);
	} else {
		_fail(ERR_FILE_UNRECOGNIZED, "The file is no map of OpenStreetMap.");
		return;
	}
	file.unref();

	if (!source->open(p_path)) {
		_fail(source->get_error(), source->get_error_message(), source->get_error_line());
		return;
	}
	builder = memnew(OSMMapBuilder(source, options));
}

OSMDeserializer::Job::~Job() {
	if (builder) {
		memdelete(builder);
	}
	if (source) {
		memdelete(source);
	}
}

Ref<DataResult> OSMDeserializer::try_deserialize_from_file(const String &p_path, const Ref<OSMOptions> &p_options) {
	Job job(p_path, p_options);
	while (job.step()) {
	}
	if (job.get_failure().is_valid()) {
		return job.get_failure();
	}
	Ref<OpenStreetMap> map;
	map.instantiate();
	return job.finish(map);
}

Ref<OpenStreetMap> OSMDeserializer::deserialize_from_file(const String &p_path, const Ref<OSMOptions> &p_options) {
	const Ref<DataResult> result = try_deserialize_from_file(p_path, p_options);
	ERR_FAIL_COND_V_MSG(!result->is_ok(), Ref<OpenStreetMap>(), vformat("OSMDeserializer.deserialize_from_file(): %s", result->get_error_message()));
	for (const String &warning : result->get_warnings()) {
		WARN_PRINT(vformat("OSMDeserializer.deserialize_from_file(): %s", warning));
	}
	return result->get_value();
}

Ref<LoadRequest> OSMDeserializer::request_deserialize_from_file_into(const String &p_path, const Ref<OpenStreetMap> &p_target, const Ref<OSMOptions> &p_options) {
	return OSMRequest::start(p_path, p_target, p_options);
}

void OSMDeserializer::_bind_methods() {
	ClassDB::bind_static_method("OSMDeserializer", D_METHOD("deserialize_from_file", "path", "options"), &OSMDeserializer::deserialize_from_file, DEFVAL(Ref<OSMOptions>()));
	ClassDB::bind_static_method("OSMDeserializer", D_METHOD("try_deserialize_from_file", "path", "options"), &OSMDeserializer::try_deserialize_from_file, DEFVAL(Ref<OSMOptions>()));
	ClassDB::bind_static_method("OSMDeserializer", D_METHOD("request_deserialize_from_file_into", "path", "target", "options"), &OSMDeserializer::request_deserialize_from_file_into, DEFVAL(Ref<OSMOptions>()));
}
