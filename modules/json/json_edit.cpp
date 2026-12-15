/**************************************************************************/
/*  json_edit.cpp                                                         */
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

#include "json_edit.h"

#include "json_reader.h"

#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "scene/main/timer.h"
#include "scene/theme/theme_db.h"

void JSONEdit::set_options(const Ref<JSONOptions> &p_options) {
	options = p_options;
}

void JSONEdit::set_check_delay(float p_seconds) {
	check_delay = MAX(p_seconds, 0.0f);
}

void JSONEdit::set_max_check_size(int p_bytes) {
	max_check_size = p_bytes < 0 ? -1 : p_bytes;
}

void JSONEdit::_text_changed() {
	if (timer->is_inside_tree()) {
		timer->start(MAX(check_delay, 0.001f));
	}
}

void JSONEdit::_text_set() {
	// `text = ...` from code: the old mark belongs to the old text.
	_clear_mark();
	_text_changed();
}

void JSONEdit::_clear_mark() {
	// The mark moves with its line when lines above it are typed or removed, so it is found by its color.
	for (int i = 0; marked_color.a > 0 && i < get_line_count(); i++) {
		if (get_line_background_color(i) == marked_color) {
			set_line_background_color(i, Color(0, 0, 0, 0));
		}
	}
	marked_color = Color(0, 0, 0, 0);
}

void JSONEdit::check() {
	_clear_mark();
	const String source = get_text();
	if (source.strip_edges().is_empty() || (max_check_size >= 0 && source.utf8().length() > max_check_size)) {
		result = DataResult::create(Variant(), OK);
		emit_signal(SNAME("checked"), result);
		return;
	}
	const Ref<JSONOptions> effective = JSONOptions::resolve(options);
	Ref<JSONReader> reader = JSONReader::open_text(source, effective);
	Variant document;
	if (reader->get_error() != OK || !reader->read_document(document)) {
		result = reader->get_result();
		if (result->get_error_line() > 0 && result->get_error_line() <= get_line_count()) {
			marked_color = theme_cache.mark_color;
			set_line_background_color(result->get_error_line() - 1, marked_color);
		}
		emit_signal(SNAME("checked"), result);
		return;
	}
	PackedStringArray warnings = reader->get_warnings();
	const Ref<DataLayout> layout = effective->get_layout();
	if (layout.is_valid() && (document.get_type() == Variant::DICTIONARY || document.get_type() == Variant::ARRAY)) {
		const Ref<DataResult> converted = layout->convert_values(document);
		warnings.append_array(converted->get_warnings());
	}
	result = DataResult::create(Variant(), OK, String(), 0, 0, String(), warnings);
	emit_signal(SNAME("checked"), result);
}

void JSONEdit::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_options", "options"), &JSONEdit::set_options);
	ClassDB::bind_method(D_METHOD("get_options"), &JSONEdit::get_options);
	ClassDB::bind_method(D_METHOD("set_check_delay", "seconds"), &JSONEdit::set_check_delay);
	ClassDB::bind_method(D_METHOD("get_check_delay"), &JSONEdit::get_check_delay);
	ClassDB::bind_method(D_METHOD("set_max_check_size", "bytes"), &JSONEdit::set_max_check_size);
	ClassDB::bind_method(D_METHOD("get_max_check_size"), &JSONEdit::get_max_check_size);
	ClassDB::bind_method(D_METHOD("get_result"), &JSONEdit::get_result);
	ClassDB::bind_method(D_METHOD("check"), &JSONEdit::check);

	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "options", PROPERTY_HINT_RESOURCE_TYPE, "JSONOptions"), "set_options", "get_options");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "check_delay", PROPERTY_HINT_RANGE, "0,10,0.01,or_greater,suffix:s"), "set_check_delay", "get_check_delay");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "max_check_size", PROPERTY_HINT_RANGE, "-1,1000000000,1,or_greater,suffix:B"), "set_max_check_size", "get_max_check_size");

	BIND_THEME_ITEM(Theme::DATA_TYPE_COLOR, JSONEdit, mark_color);

	ADD_SIGNAL(MethodInfo("checked", PropertyInfo(Variant::OBJECT, "result", PROPERTY_HINT_RESOURCE_TYPE, "DataResult")));
}

JSONEdit::JSONEdit() {
	result = DataResult::create(Variant(), OK);
	timer = memnew(Timer);
	timer->set_one_shot(true);
	add_child(timer, false, INTERNAL_MODE_FRONT);
	timer->connect("timeout", callable_mp(this, &JSONEdit::check));
	connect("text_changed", callable_mp(this, &JSONEdit::_text_changed));
	connect("text_set", callable_mp(this, &JSONEdit::_text_set));
}
