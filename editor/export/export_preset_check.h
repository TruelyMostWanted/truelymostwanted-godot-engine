/**************************************************************************/
/*  export_preset_check.h                                                 */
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

#include "core/object/ref_counted.h"
#include "core/string/string_name.h"
#include "core/string/ustring.h"
#include "core/templates/rb_set.h"
#include "core/templates/vector.h"

class EditorExportPreset;

// One thing that is wrong with a preset, and what helps.
struct ExportProblem {
	enum Action {
		ACTION_NONE, // The editor knows no way, the text says everything.
		ACTION_INSTALL_TOOL,
		ACTION_MANAGE_TEMPLATES,
		ACTION_SETUP_ANDROID,
		ACTION_SHOW_PROJECT_SETTING,
		ACTION_SHOW_OPTION,
	};

	String text;
	bool blocking = true; // False: only a hint, the export works.
	Action action = ACTION_NONE;
	String action_text;
	StringName target; // The tool, the project setting or the option of the action.

	bool operator==(const ExportProblem &p_other) const;
	bool operator!=(const ExportProblem &p_other) const { return !(*this == p_other); }
};

// Asks the platform whether a preset can be exported, and sorts its answer into single problems.
class ExportPresetCheck {
public:
	enum State {
		STATE_READY,
		STATE_NO_PATH,
		STATE_PROBLEMS,
	};

private:
	bool exportable = false;
	bool path_set = false;
	bool templates_missing = false;
	Vector<ExportProblem> problems; // The blocking ones first.
	Vector<ExportProblem> hints;

	void _add(const ExportProblem &p_problem);
	void _add_tools(const Ref<EditorExportPreset> &p_preset);
	void _add_templates(const Vector<String> &p_files);
	void _add_android_sdk(const Ref<EditorExportPreset> &p_preset, Vector<String> &r_lines);
	void _add_lines(const Ref<EditorExportPreset> &p_preset, const Vector<String> &p_lines);
	void _add_texture_formats(const Ref<EditorExportPreset> &p_preset);
	void _finish();

	static bool _can_do_without(const Ref<EditorExportPreset> &p_preset, const Vector<String> &p_lines, const StringName &p_option, bool p_templates_missing);
	static bool _texture_format_blocks(const Ref<EditorExportPreset> &p_preset, bool p_mobile);

public:
	static ExportPresetCheck run(const Ref<EditorExportPreset> &p_preset);

	// Every feature tag an export of this preset has.
	static RBSet<String> get_features(const Ref<EditorExportPreset> &p_preset);

	State get_state() const;
	bool can_export() const { return exportable; }
	bool are_templates_missing() const { return templates_missing; }
	const Vector<ExportProblem> &get_problems() const { return problems; }
	int get_blocking_count() const;
	String get_blocking_text() const; // One problem per line.
};
