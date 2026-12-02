/**************************************************************************/
/*  data_edit.cpp                                                         */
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

#include "data_edit.h"

#include "core/config/project_settings.h"
#include "core/io/data_table_schema.h"
#include "core/io/json.h"
#include "core/io/resource_text_serializer.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "scene/main/timer.h"
#include "scene/resources/data_syntax_highlighter.h"
#include "scene/scene_string_names.h"
#include "scene/theme/theme_db.h"

// DataTable.Format -> ResourceTextSerializer.Format and the class of the format.
static const ResourceTextSerializer::Format SERIALIZER_FORMATS[] = {
	ResourceTextSerializer::FORMAT_JSON,
	ResourceTextSerializer::FORMAT_CSV,
	ResourceTextSerializer::FORMAT_INI,
	ResourceTextSerializer::FORMAT_XML,
	ResourceTextSerializer::FORMAT_YAML,
	ResourceTextSerializer::FORMAT_TOML,
};
static const char *FORMAT_CLASSES[] = { "JSON", "CSV", "INI", "XML", "YAML", "TOML" };

static bool _same_lines(const PackedInt32Array &p_a, const PackedInt32Array &p_b) {
	if (p_a.size() != p_b.size()) {
		return false;
	}
	for (int i = 0; i < p_a.size(); i++) {
		if (p_a[i] != p_b[i]) {
			return false;
		}
	}
	return true;
}

bool DataEdit::_is_text_format(DataTable::Format p_format) {
	return p_format >= DataTable::FORMAT_JSON && p_format <= DataTable::FORMAT_TOML;
}

bool DataEdit::get_format_of_target(const Ref<Resource> &p_target, DataTable::Format &r_format) {
	if (Object::cast_to<TextDataFile>(p_target.ptr()) == nullptr) {
		return false;
	}
	for (int i = 0; i <= DataTable::FORMAT_TOML; i++) {
		if (p_target->is_class(FORMAT_CLASSES[i])) {
			r_format = DataTable::Format(i);
			return true;
		}
	}
	return false;
}

void DataEdit::set_format(DataTable::Format p_format) {
	ERR_FAIL_COND_MSG(!_is_text_format(p_format), "DataEdit only supports the text formats JSON, CSV, INI, XML, YAML and TOML.");
	if (format == p_format) {
		return;
	}
	format = p_format;
	_update_highlighter();
	if (target.is_valid()) {
		DataTable::Format target_format;
		if (!get_format_of_target(target, target_format) || target_format != format) {
			target.unref();
		}
	}
	_reset_check();
}

void DataEdit::_reset_check() {
	_set_result(CHECK_STATE_UNCHECKED, String(), 0, 0, Ref<DataTableValidation>(), PackedInt32Array());
	_clear_marks();
	if (is_inside_tree() && check_delay > 0) {
		check_timer->start(check_delay);
	}
}

void DataEdit::set_target(const Ref<Resource> &p_target) {
	if (p_target.is_valid()) {
		DataTable::Format target_format;
		ERR_FAIL_COND_MSG(!get_format_of_target(p_target, target_format), "The target of a DataEdit has to be a JSON, CSV, INI, XML, YAML or TOML resource.");
		target = p_target;
		set_format(target_format);
	} else {
		target.unref();
	}
	_update_highlighter(); // The delimiter of a CSV target.
	_reset_check();
}

void DataEdit::set_schema(const Ref<DataTableSchema> &p_schema) {
	schema = p_schema;
}

void DataEdit::set_check_delay(float p_seconds) {
	check_delay = MAX(p_seconds, 0.0f);
	if (check_delay <= 0) {
		check_timer->stop();
	}
}

void DataEdit::set_max_check_size(int p_bytes) {
	max_check_size = MAX(p_bytes, -1);
}

int64_t DataEdit::_get_check_limit() const {
	if (max_check_size >= 0) {
		return max_check_size;
	}
	return int64_t(GLOBAL_GET("application/data_tables/document_limit_mb")) * 1024 * 1024;
}

void DataEdit::_update_highlighter() {
	// A highlighter that the user set (the script editor sets its own) stays.
	const Ref<SyntaxHighlighter> current = get_syntax_highlighter();
	if (current.is_valid() && !Object::cast_to<DataSyntaxHighlighter>(current.ptr())) {
		return;
	}
	Ref<DataSyntaxHighlighter> highlighter = DataSyntaxHighlighter::create(format);
	if (highlighter.is_null()) {
		set_syntax_highlighter(Ref<SyntaxHighlighter>());
		return;
	}
	DataSyntaxHighlighter::Colors colors;
	colors.text = theme_cache.text_color;
	colors.symbol = theme_cache.symbol_color;
	colors.number = theme_cache.number_color;
	colors.string = theme_cache.string_color;
	colors.comment = theme_cache.comment_color;
	colors.keyword = theme_cache.keyword_color;
	colors.function = theme_cache.function_color;
	colors.member = theme_cache.member_variable_color;
	colors.base_type = theme_cache.base_type_color;
	highlighter->set_colors(colors);
	if (format == DataTable::FORMAT_CSV && target.is_valid()) {
		const String delimiter = target->get("delimiter");
		if (delimiter.length() == 1) {
			highlighter->set_delimiter(delimiter[0]);
		}
	}
	set_syntax_highlighter(highlighter);
}

void DataEdit::_text_changed_cb() {
	if (check_delay > 0 && is_inside_tree()) {
		check_timer->start(check_delay);
	}
}

void DataEdit::_check_timeout() {
	_run_check(false);
}

void DataEdit::check() {
	_run_check(true);
}

void DataEdit::_clear_marks() {
	// Over the full range of the marks of the last check, so no stale mark stays when lines were inserted or removed.
	const int line_count = get_line_count();
	for (int line : marked_lines) {
		if (line >= 0 && line < line_count) {
			set_line_background_color(line, Color(0, 0, 0, 0));
			set_line_gutter_text(line, issue_gutter, String());
		}
	}
	marked_lines.clear();
	line_messages.clear();
}

void DataEdit::_mark_line(int p_line, const String &p_message) {
	if (p_line < 0 || p_line >= get_line_count() || line_messages.has(p_line)) {
		return;
	}
	line_messages[p_line] = p_message;
	marked_lines.push_back(p_line);
	set_line_background_color(p_line, theme_cache.mark_color);
	set_line_gutter_text(p_line, issue_gutter, U"!");
	set_line_gutter_item_color(p_line, issue_gutter, theme_cache.mark_gutter_color);
}

void DataEdit::_set_result(CheckState p_state, const String &p_message, int p_line, int p_column, const Ref<DataTableValidation> &p_validation, const PackedInt32Array &p_issue_lines) {
	const bool changed = p_state != check_state || p_message != error_message || p_line != error_line || p_column != error_column || !_same_lines(p_issue_lines, issue_lines);
	check_state = p_state;
	error_message = p_message;
	error_line = p_line;
	error_column = p_column;
	validation = p_validation;
	issue_lines = p_issue_lines;
	if (changed) {
		emit_signal(SNAME("checked"), (int)check_state);
	}
}

void DataEdit::_run_check(bool p_forced) {
	_clear_marks();
	const String source = get_text();
	const int64_t size = source.utf8().length();
	if (size > _get_check_limit() || (!p_forced && size > AUTO_CHECK_MAX_SIZE)) {
		_set_result(CHECK_STATE_SKIPPED, String(), 0, 0, Ref<DataTableValidation>(), PackedInt32Array());
		return;
	}

	// The temporary instance lives for this check only, so the parsed data of a large text is not kept.
	Ref<TextDataFile> file = target;
	if (file.is_null()) {
		if (!ClassDB::class_exists(FORMAT_CLASSES[format])) {
			if (!unavailable_reported) {
				unavailable_reported = true;
				WARN_PRINT(vformat("DataEdit: the %s format is not available in this build, the text is not checked.", FORMAT_CLASSES[format]));
			}
			_set_result(CHECK_STATE_UNCHECKED, String(), 0, 0, Ref<DataTableValidation>(), PackedInt32Array());
			return;
		}
		file = ResourceTextSerializer::create_data_format(SERIALIZER_FORMATS[format]);
	}
	ERR_FAIL_COND(file.is_null());

	// A target that already holds this text (a dock patch that came back, or an earlier check) is not parsed again,
	// so `changed` is not emitted a second time.
	const bool parsed = file->get_parsed_text() == source && !source.is_empty();
	const bool parse_failed = parsed ? !file->get_error_message().is_empty() : file->parse(source, true) != OK;
	if (parse_failed) {
		// JSON::get_error_line() counts from 0 like Godot; every other format counts from 1.
		const int line = MAX(file->get_error_line(), 0) + (Object::cast_to<JSON>(file.ptr()) ? 1 : 0);
		PackedInt32Array lines;
		if (line > 0) {
			lines.push_back(line);
		}
		_mark_line(line - 1, file->get_error_message());
		_set_result(CHECK_STATE_INVALID, file->get_error_message(), line, MAX(file->get_error_column(), 0), Ref<DataTableValidation>(), lines);
		return;
	}

	if (schema.is_valid()) {
		Ref<DataTableValidation> result = file->validate(schema, validation_options);
		if (result.is_valid() && !result->is_valid()) {
			const int count = result->get_issue_count();
			PackedInt32Array lines;
			for (int i = 0; i < count; i++) {
				const int line = result->get_issue_line(i);
				if (line > 0) {
					_mark_line(line - 1, result->get_issue_message(i));
					if (!lines.has(line)) {
						lines.push_back(line);
					}
				}
			}
			lines.sort();
			const int first_line = result->get_issue_line(0);
			const String first = first_line > 0 ? vformat(RTR("Line %d: %s"), first_line, result->get_issue_message(0)) : result->get_issue_message(0);
			_set_result(CHECK_STATE_INVALID, first, first_line, 0, result, lines);
			return;
		}
		_set_result(CHECK_STATE_VALID, String(), 0, 0, result, PackedInt32Array());
		return;
	}
	_set_result(CHECK_STATE_VALID, String(), 0, 0, Ref<DataTableValidation>(), PackedInt32Array());
}

void DataEdit::_offset_to_position(int64_t p_offset, int &r_line, int &r_column) const {
	const int line_count = get_line_count();
	int64_t remaining = MAX(p_offset, (int64_t)0);
	for (int line = 0; line < line_count; line++) {
		const int length = get_line(line).length();
		if (remaining <= length || line == line_count - 1) {
			r_line = line;
			r_column = MIN((int)remaining, length);
			return;
		}
		remaining -= length + 1; // The line break.
	}
	r_line = 0;
	r_column = 0;
}

void DataEdit::splice(int64_t p_from, int64_t p_to, const String &p_text) {
	ERR_FAIL_COND(p_from < 0 || p_to < p_from);
	int from_line, from_column, to_line, to_column;
	_offset_to_position(p_from, from_line, from_column);
	_offset_to_position(p_to, to_line, to_column);
	begin_complex_operation();
	if (from_line == 0 && from_column == 0 && to_line == get_line_count() - 1 && to_column == get_line(to_line).length()) {
		// The whole text (a fallback of a patch): select all + insert, never set_text().
		select_all();
		insert_text_at_caret(p_text);
	} else {
		remove_text(from_line, from_column, to_line, to_column);
		insert_text(p_text, from_line, from_column);
	}
	end_complex_operation();
	// The patch is one entry of the caller's undo; typing after it starts a new local history.
	clear_undo_history();
}

String DataEdit::get_tooltip(const Point2 &p_pos) const {
	const Vector2i hovered = get_hovered_gutter();
	if (hovered.x == issue_gutter && issue_gutter >= 0) {
		const HashMap<int, String>::ConstIterator found = line_messages.find(hovered.y);
		if (found) {
			return found->value;
		}
	}
	return CodeEdit::get_tooltip(p_pos);
}

void DataEdit::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_THEME_CHANGED: {
			theme_cache.text_color = get_theme_color(SceneStringName(font_color));
			set_gutter_width(issue_gutter, get_line_height());
			_update_highlighter();
		} break;

		case NOTIFICATION_EXIT_TREE: {
			check_timer->stop();
		} break;
	}
}

void DataEdit::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_format", "format"), &DataEdit::set_format);
	ClassDB::bind_method(D_METHOD("get_format"), &DataEdit::get_format);
	ClassDB::bind_method(D_METHOD("set_target", "target"), &DataEdit::set_target);
	ClassDB::bind_method(D_METHOD("get_target"), &DataEdit::get_target);
	ClassDB::bind_method(D_METHOD("set_schema", "schema"), &DataEdit::set_schema);
	ClassDB::bind_method(D_METHOD("get_schema"), &DataEdit::get_schema);
	ClassDB::bind_method(D_METHOD("set_check_delay", "seconds"), &DataEdit::set_check_delay);
	ClassDB::bind_method(D_METHOD("get_check_delay"), &DataEdit::get_check_delay);
	ClassDB::bind_method(D_METHOD("set_max_check_size", "bytes"), &DataEdit::set_max_check_size);
	ClassDB::bind_method(D_METHOD("get_max_check_size"), &DataEdit::get_max_check_size);

	ClassDB::bind_method(D_METHOD("check"), &DataEdit::check);
	ClassDB::bind_method(D_METHOD("get_check_state"), &DataEdit::get_check_state);
	ClassDB::bind_method(D_METHOD("get_error_message"), &DataEdit::get_error_message);
	ClassDB::bind_method(D_METHOD("get_error_line"), &DataEdit::get_error_line);
	ClassDB::bind_method(D_METHOD("get_error_column"), &DataEdit::get_error_column);
	ClassDB::bind_method(D_METHOD("get_validation"), &DataEdit::get_validation);
	ClassDB::bind_method(D_METHOD("get_issue_lines"), &DataEdit::get_issue_lines);
	ClassDB::bind_method(D_METHOD("splice", "from", "to", "text"), &DataEdit::splice);

	ADD_PROPERTY(PropertyInfo(Variant::INT, "format", PROPERTY_HINT_ENUM, "JSON,CSV,INI,XML,YAML,TOML"), "set_format", "get_format");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "target", PROPERTY_HINT_RESOURCE_TYPE, "Resource"), "set_target", "get_target");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "schema", PROPERTY_HINT_RESOURCE_TYPE, "DataTableSchema"), "set_schema", "get_schema");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "check_delay", PROPERTY_HINT_RANGE, "0,10,0.05,or_greater,suffix:s"), "set_check_delay", "get_check_delay");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "max_check_size", PROPERTY_HINT_RANGE, "-1,1073741824,1,suffix:B"), "set_max_check_size", "get_max_check_size");

	ADD_SIGNAL(MethodInfo("checked", PropertyInfo(Variant::INT, "state", PROPERTY_HINT_ENUM, "Unchecked,Skipped,Valid,Invalid", PROPERTY_USAGE_DEFAULT | PROPERTY_USAGE_CLASS_IS_ENUM, "DataEdit.CheckState")));

	BIND_ENUM_CONSTANT(CHECK_STATE_UNCHECKED);
	BIND_ENUM_CONSTANT(CHECK_STATE_SKIPPED);
	BIND_ENUM_CONSTANT(CHECK_STATE_VALID);
	BIND_ENUM_CONSTANT(CHECK_STATE_INVALID);

	BIND_THEME_ITEM(Theme::DATA_TYPE_COLOR, DataEdit, mark_color);
	BIND_THEME_ITEM(Theme::DATA_TYPE_COLOR, DataEdit, mark_gutter_color);
	BIND_THEME_ITEM(Theme::DATA_TYPE_COLOR, DataEdit, symbol_color);
	BIND_THEME_ITEM(Theme::DATA_TYPE_COLOR, DataEdit, number_color);
	BIND_THEME_ITEM(Theme::DATA_TYPE_COLOR, DataEdit, string_color);
	BIND_THEME_ITEM(Theme::DATA_TYPE_COLOR, DataEdit, comment_color);
	BIND_THEME_ITEM(Theme::DATA_TYPE_COLOR, DataEdit, keyword_color);
	BIND_THEME_ITEM(Theme::DATA_TYPE_COLOR, DataEdit, function_color);
	BIND_THEME_ITEM(Theme::DATA_TYPE_COLOR, DataEdit, member_variable_color);
	BIND_THEME_ITEM(Theme::DATA_TYPE_COLOR, DataEdit, base_type_color);
}

DataEdit::DataEdit() {
	set_draw_line_numbers(true);
	set_auto_indent_enabled(true);

	add_gutter();
	issue_gutter = get_gutter_count() - 1;
	set_gutter_name(issue_gutter, "data_edit_issues");
	set_gutter_type(issue_gutter, TextEdit::GUTTER_TYPE_STRING);
	set_gutter_draw(issue_gutter, true);

	validation_options.instantiate();
	validation_options->set_keep_positions(true);
	validation_options->set_max_issues(MAX_ISSUES);

	check_timer = memnew(Timer);
	check_timer->set_one_shot(true);
	add_child(check_timer, false, INTERNAL_MODE_FRONT);
	check_timer->connect("timeout", callable_mp(this, &DataEdit::_check_timeout));
	connect(SceneStringName(text_changed), callable_mp(this, &DataEdit::_text_changed_cb));
	connect("text_set", callable_mp(this, &DataEdit::_text_changed_cb));
	// The highlighter is set when the theme arrives (a highlighter made in the constructor would be a default value).
}
