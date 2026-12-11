/**************************************************************************/
/*  csv_options.cpp                                                       */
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

#include "csv_options.h"

#include "core/config/project_settings.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "core/os/mutex.h"

static Mutex default_mutex;
static Ref<CSVOptions> default_options;

void CSVOptions::register_settings() {
	GLOBAL_DEF_BASIC(PropertyInfo(Variant::INT, SETTING_SEPARATOR, PROPERTY_HINT_ENUM, "Auto,Comma,Semicolon,Tab"), 0);
	GLOBAL_DEF_BASIC(PropertyInfo(Variant::BOOL, SETTING_HEADER), true);
	GLOBAL_DEF_BASIC(PropertyInfo(Variant::INT, SETTING_LINE_ENDING, PROPERTY_HINT_ENUM, "LF,CRLF"), int(LINE_ENDING_LF));
}

Ref<CSVOptions> CSVOptions::create_from_project_settings() {
	Ref<CSVOptions> options;
	options.instantiate();
	const ProjectSettings *settings = ProjectSettings::get_singleton();
	if (settings == nullptr) {
		return options;
	}
	static const char *separators[] = { "", ",", ";", "\t" };
	const int separator_index = CLAMP(int(settings->get_setting_with_override(SETTING_SEPARATOR)), 0, 3);
	options->separator = separators[separator_index];
	options->header = settings->get_setting_with_override(SETTING_HEADER);
	options->line_ending = LineEndingStyle(CLAMP(int(settings->get_setting_with_override(SETTING_LINE_ENDING)), 0, int(LINE_ENDING_CRLF)));
	options->mapping = DataMapperOptions::create_from_project_settings();
	return options;
}

void CSVOptions::_settings_changed() {
	clear_default();
}

void CSVOptions::clear_default() {
	MutexLock lock(default_mutex);
	default_options.unref();
}

Ref<CSVOptions> CSVOptions::get_default() {
	{
		MutexLock lock(default_mutex);
		if (default_options.is_valid()) {
			return default_options;
		}
	}
	ProjectSettings *project = ProjectSettings::get_singleton();
	if (project != nullptr) {
		const Callable changed = callable_mp_static(&CSVOptions::_settings_changed);
		if (!project->is_connected("settings_changed", changed)) {
			project->connect("settings_changed", changed);
		}
	}
	Ref<CSVOptions> options = create_from_project_settings();
	MutexLock lock(default_mutex);
	default_options = options;
	return default_options;
}

void CSVOptions::set_key(const String &p_key) {
	key = p_key;
	emit_changed();
}

String CSVOptions::get_key() const {
	return key;
}

void CSVOptions::set_separator(const String &p_separator) {
	if (!p_separator.is_empty()) {
		ERR_FAIL_COND_MSG(p_separator.length() != 1, "CSVOptions.separator needs one character (or an empty text to detect it).");
		const char32_t c = p_separator[0];
		ERR_FAIL_COND_MSG(c == '"' || c == '\n' || c == '\r', "CSVOptions.separator cannot be a double quote or a line break.");
	}
	separator = p_separator;
	emit_changed();
}

String CSVOptions::get_separator() const {
	return separator;
}

void CSVOptions::set_header(bool p_header) {
	header = p_header;
	emit_changed();
}

bool CSVOptions::has_header() const {
	return header;
}

void CSVOptions::set_line_ending(LineEndingStyle p_line_ending) {
	ERR_FAIL_INDEX(int(p_line_ending), 2);
	line_ending = p_line_ending;
	emit_changed();
}

CSVOptions::LineEndingStyle CSVOptions::get_line_ending() const {
	return line_ending;
}

void CSVOptions::set_layout(const Ref<DataLayout> &p_layout) {
	layout = p_layout;
	emit_changed();
}

Ref<DataLayout> CSVOptions::get_layout() const {
	return layout;
}

void CSVOptions::set_build_on_worker(bool p_enable) {
	build_on_worker = p_enable;
	emit_changed();
}

bool CSVOptions::is_build_on_worker() const {
	return build_on_worker;
}

void CSVOptions::set_mapping(const Ref<DataMapperOptions> &p_mapping) {
	if (p_mapping.is_null()) {
		mapping.instantiate();
	} else {
		mapping = p_mapping;
	}
	emit_changed();
}

Ref<DataMapperOptions> CSVOptions::get_mapping() const {
	return mapping;
}

Ref<CSVOptions> CSVOptions::duplicate_for_request() const {
	return duplicate_deep(RESOURCE_DEEP_DUPLICATE_ALL);
}

void CSVOptions::_bind_methods() {
	ClassDB::bind_static_method("CSVOptions", D_METHOD("create_from_project_settings"), &CSVOptions::create_from_project_settings);

	ClassDB::bind_method(D_METHOD("set_key", "key"), &CSVOptions::set_key);
	ClassDB::bind_method(D_METHOD("get_key"), &CSVOptions::get_key);
	ClassDB::bind_method(D_METHOD("set_separator", "separator"), &CSVOptions::set_separator);
	ClassDB::bind_method(D_METHOD("get_separator"), &CSVOptions::get_separator);
	ClassDB::bind_method(D_METHOD("set_header", "header"), &CSVOptions::set_header);
	ClassDB::bind_method(D_METHOD("has_header"), &CSVOptions::has_header);
	ClassDB::bind_method(D_METHOD("set_line_ending", "line_ending"), &CSVOptions::set_line_ending);
	ClassDB::bind_method(D_METHOD("get_line_ending"), &CSVOptions::get_line_ending);
	ClassDB::bind_method(D_METHOD("set_layout", "layout"), &CSVOptions::set_layout);
	ClassDB::bind_method(D_METHOD("get_layout"), &CSVOptions::get_layout);
	ClassDB::bind_method(D_METHOD("set_build_on_worker", "build_on_worker"), &CSVOptions::set_build_on_worker);
	ClassDB::bind_method(D_METHOD("is_build_on_worker"), &CSVOptions::is_build_on_worker);
	ClassDB::bind_method(D_METHOD("set_mapping", "mapping"), &CSVOptions::set_mapping);
	ClassDB::bind_method(D_METHOD("get_mapping"), &CSVOptions::get_mapping);

	ADD_PROPERTY(PropertyInfo(Variant::STRING, "key", PROPERTY_HINT_PLACEHOLDER_TEXT, "None; a Dictionary gets a generated key column"), "set_key", "get_key");
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "separator", PROPERTY_HINT_PLACEHOLDER_TEXT, "Detect when reading; comma (tab for .tsv) when writing"), "set_separator", "get_separator");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "header"), "set_header", "has_header");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "line_ending", PROPERTY_HINT_ENUM, "LF,CRLF"), "set_line_ending", "get_line_ending");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "layout", PROPERTY_HINT_RESOURCE_TYPE, "DataLayout"), "set_layout", "get_layout");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "build_on_worker"), "set_build_on_worker", "is_build_on_worker");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "mapping", PROPERTY_HINT_RESOURCE_TYPE, "DataMapperOptions", PROPERTY_USAGE_DEFAULT | PROPERTY_USAGE_EDITOR_INSTANTIATE_OBJECT), "set_mapping", "get_mapping");
	// Documented as null: an instantiated object default is not allowed (ClassDB warns); the getter never returns null.
	ClassDB::set_property_default_value(get_class_static(), "mapping", Variant());

	BIND_ENUM_CONSTANT(LINE_ENDING_LF);
	BIND_ENUM_CONSTANT(LINE_ENDING_CRLF);
}

CSVOptions::CSVOptions() {
	mapping.instantiate();
}
