/**************************************************************************/
/*  binary_record_options.cpp                                             */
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

#include "binary_record_options.h"

#include "core/config/project_settings.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "core/os/mutex.h"

static Mutex default_mutex;
static Ref<BinaryRecordOptions> default_options;

Ref<BinaryRecordOptions> BinaryRecordOptions::create_from_project_settings() {
	Ref<BinaryRecordOptions> options;
	options.instantiate();
	options->mapping = DataMapperOptions::create_from_project_settings();
	return options;
}

void BinaryRecordOptions::_settings_changed() {
	clear_default();
}

void BinaryRecordOptions::clear_default() {
	MutexLock lock(default_mutex);
	default_options.unref();
}

Ref<BinaryRecordOptions> BinaryRecordOptions::get_default() {
	{
		MutexLock lock(default_mutex);
		if (default_options.is_valid()) {
			return default_options;
		}
	}
	ProjectSettings *project = ProjectSettings::get_singleton();
	if (project != nullptr) {
		const Callable changed = callable_mp_static(&BinaryRecordOptions::_settings_changed);
		if (!project->is_connected("settings_changed", changed)) {
			project->connect("settings_changed", changed);
		}
	}
	Ref<BinaryRecordOptions> options = create_from_project_settings();
	MutexLock lock(default_mutex);
	default_options = options;
	return default_options;
}

void BinaryRecordOptions::set_key(const String &p_key) {
	key = p_key;
	emit_changed();
}

String BinaryRecordOptions::get_key() const {
	return key;
}

void BinaryRecordOptions::set_build_on_worker(bool p_enable) {
	build_on_worker = p_enable;
	emit_changed();
}

bool BinaryRecordOptions::is_build_on_worker() const {
	return build_on_worker;
}

void BinaryRecordOptions::set_mapping(const Ref<DataMapperOptions> &p_mapping) {
	if (p_mapping.is_null()) {
		mapping.instantiate();
	} else {
		mapping = p_mapping;
	}
	emit_changed();
}

Ref<DataMapperOptions> BinaryRecordOptions::get_mapping() const {
	return mapping;
}

Ref<BinaryRecordOptions> BinaryRecordOptions::duplicate_for_request() const {
	return duplicate_deep(RESOURCE_DEEP_DUPLICATE_ALL);
}

void BinaryRecordOptions::_bind_methods() {
	ClassDB::bind_static_method("BinaryRecordOptions", D_METHOD("create_from_project_settings"), &BinaryRecordOptions::create_from_project_settings);

	ClassDB::bind_method(D_METHOD("set_key", "key"), &BinaryRecordOptions::set_key);
	ClassDB::bind_method(D_METHOD("get_key"), &BinaryRecordOptions::get_key);
	ClassDB::bind_method(D_METHOD("set_build_on_worker", "build_on_worker"), &BinaryRecordOptions::set_build_on_worker);
	ClassDB::bind_method(D_METHOD("is_build_on_worker"), &BinaryRecordOptions::is_build_on_worker);
	ClassDB::bind_method(D_METHOD("set_mapping", "mapping"), &BinaryRecordOptions::set_mapping);
	ClassDB::bind_method(D_METHOD("get_mapping"), &BinaryRecordOptions::get_mapping);

	ADD_PROPERTY(PropertyInfo(Variant::STRING, "key", PROPERTY_HINT_PLACEHOLDER_TEXT, "None; a Dictionary gets a generated key field"), "set_key", "get_key");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "build_on_worker"), "set_build_on_worker", "is_build_on_worker");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "mapping", PROPERTY_HINT_RESOURCE_TYPE, "DataMapperOptions", PROPERTY_USAGE_DEFAULT | PROPERTY_USAGE_EDITOR_INSTANTIATE_OBJECT), "set_mapping", "get_mapping");
	// Documented as null: an instantiated object default is not allowed (ClassDB warns); the getter never returns null.
	ClassDB::set_property_default_value(get_class_static(), "mapping", Variant());
}

BinaryRecordOptions::BinaryRecordOptions() {
	mapping.instantiate();
}
