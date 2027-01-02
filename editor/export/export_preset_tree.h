/**************************************************************************/
/*  export_preset_tree.h                                                  */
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

#include "editor/export/export_preset_check.h"
#include "scene/gui/tree.h"

// The presets of the project, each with the icon of its platform, a play sign when it is runnable, and its state.
class ExportPresetTree : public Tree {
	GDCLASS(ExportPresetTree, Tree);

	enum Column {
		COLUMN_NAME,
		COLUMN_RUNNABLE,
		COLUMN_STATE,
		COLUMN_STATE_ICON,
		COLUMN_MAX,
	};

	struct Entry {
		ExportPresetCheck check;
		bool checked = false;
	};
	LocalVector<Entry> entries;
	bool selecting = false; // The selection is changed by code.

	void _update_entry(int p_index);
	void _item_selected();

	Variant get_drag_data_fw(const Point2 &p_point, Control *p_from);
	bool can_drop_data_fw(const Point2 &p_point, const Variant &p_data, Control *p_from) const;
	void drop_data_fw(const Point2 &p_point, const Variant &p_data, Control *p_from);

protected:
	void _notification(int p_what);
	static void _bind_methods();

public:
	// Reads the presets again. Their states are unknown until they are checked.
	void update_presets();
	void check_preset(int p_index);
	void check_all_presets();
	const ExportPresetCheck &get_check(int p_index) const;
	bool are_all_presets_ready() const;

	int get_preset_count() const { return entries.size(); }
	int get_current() const;
	void select_preset(int p_index); // Emits no signal. -1 selects nothing.

	ExportPresetTree();
};
