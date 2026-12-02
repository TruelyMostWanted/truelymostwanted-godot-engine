/**************************************************************************/
/*  data_edit.h                                                           */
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

#include "core/io/data_table.h"
#include "core/io/data_table_validation.h"
#include "core/io/text_data_file.h"
#include "core/templates/hash_map.h"
#include "core/templates/local_vector.h"
#include "scene/gui/code_edit.h"

class DataSyntaxHighlighter;
class DataTableSchema;
class Timer;

// A CodeEdit for the text formats of DataTable (JSON, CSV, INI, XML, YAML, TOML): it highlights the format and checks the
// text while the user pauses typing. The check parses into an optional `target` (or a temporary instance of the format)
// and, with a `schema`, validates the parsed data; errors and issues mark their lines. It writes text only, so
// comments and formatting of the text are never touched (#584).
class DataEdit : public CodeEdit {
	GDCLASS(DataEdit, CodeEdit);

public:
	enum CheckState {
		CHECK_STATE_UNCHECKED, // Not checked yet, or no checker for the format.
		CHECK_STATE_SKIPPED, // The text is above the size limit of the check; check() runs it up to max_check_size.
		CHECK_STATE_VALID,
		CHECK_STATE_INVALID,
	};

	// At most this many schema issues are collected per check; all with a line are marked.
	static constexpr int MAX_ISSUES = 200;
	// The check after a pause of typing runs up to this size (bytes); above it only check() runs.
	static constexpr int64_t AUTO_CHECK_MAX_SIZE = 256 * 1024;

private:
	DataTable::Format format = DataTable::FORMAT_JSON;
	Ref<Resource> target;
	Ref<DataTableSchema> schema;
	float check_delay = 0.5;
	int max_check_size = -1;

	Timer *check_timer = nullptr;
	int issue_gutter = -1;
	Ref<DataTableValidationOptions> validation_options;

	CheckState check_state = CHECK_STATE_UNCHECKED;
	String error_message;
	int error_line = 0;
	int error_column = 0;
	Ref<DataTableValidation> validation;
	PackedInt32Array issue_lines; // 1-based, sorted.
	HashMap<int, String> line_messages; // Marked lines (0-based) and their message.
	LocalVector<int> marked_lines; // 0-based.
	bool unavailable_reported = false;

	struct ThemeCache {
		Color mark_color;
		Color mark_gutter_color;
		Color text_color;
		Color symbol_color;
		Color number_color;
		Color string_color;
		Color comment_color;
		Color keyword_color;
		Color function_color;
		Color member_variable_color;
		Color base_type_color;
	} theme_cache;

	static bool _is_text_format(DataTable::Format p_format);
	void _update_highlighter();
	void _text_changed_cb();
	void _check_timeout();
	void _run_check(bool p_forced);
	void _reset_check();
	// Clears the line background of the marked lines: a DataEdit owns the line backgrounds of its text.
	void _clear_marks();
	void _mark_line(int p_line, const String &p_message);
	void _set_result(CheckState p_state, const String &p_message, int p_line, int p_column, const Ref<DataTableValidation> &p_validation, const PackedInt32Array &p_issue_lines);
	int64_t _get_check_limit() const;
	void _offset_to_position(int64_t p_offset, int &r_line, int &r_column) const;

protected:
	void _notification(int p_what);
	static void _bind_methods();

public:
	// The format of a JSON, CSV, INI, XML, YAML or TOML resource; false for other resources.
	static bool get_format_of_target(const Ref<Resource> &p_target, DataTable::Format &r_format);

	void set_format(DataTable::Format p_format);
	DataTable::Format get_format() const { return format; }
	void set_target(const Ref<Resource> &p_target);
	Ref<Resource> get_target() const { return target; }
	void set_schema(const Ref<DataTableSchema> &p_schema);
	Ref<DataTableSchema> get_schema() const { return schema; }
	void set_check_delay(float p_seconds);
	float get_check_delay() const { return check_delay; }
	void set_max_check_size(int p_bytes);
	int get_max_check_size() const { return max_check_size; }

	// Checks the text now (also above AUTO_CHECK_MAX_SIZE, up to the limit) and emits `checked` if the result changed.
	void check();
	CheckState get_check_state() const { return check_state; }
	String get_error_message() const { return error_message; }
	// 1-based; 0 = no error or unknown.
	int get_error_line() const { return error_line; }
	int get_error_column() const { return error_column; }
	Ref<DataTableValidation> get_validation() const { return validation; }
	PackedInt32Array get_issue_lines() const { return issue_lines; }

	// Replaces the characters [p_from, p_to) of the text (offsets in characters, lines joined by "\n") as one undoable
	// edit; caret, scroll and folding stay. The history is cleared: the patch is undone by the caller.
	void splice(int64_t p_from, int64_t p_to, const String &p_text);

	virtual String get_tooltip(const Point2 &p_pos) const override;

	DataEdit();
};

VARIANT_ENUM_CAST(DataEdit::CheckState);
