/**************************************************************************/
/*  file_data_inspector_plugin.h                                          */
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

#include "core/variant/variant.h"
#include "editor/inspector/editor_inspector.h"

class Control;

// The read-only preview of a data file in the Inspector (mock-up `inspector-data-preview.png`, #871): format, size, content
// (lists, records, names), the DataLayout file next to it and the first records as a small table. No buttons: the file is
// edited as text or in a dock (View Mode and Edit Mode). Takes the place of the property list of a data text file.
class FileDataInspectorPlugin : public EditorInspectorPlugin {
	GDCLASS(FileDataInspectorPlugin, EditorInspectorPlugin);

public:
	static constexpr int PREVIEW_RECORDS = 3;
	static constexpr int PREVIEW_COLUMNS = 3;

	// What the preview shows, from the file on disk.
	struct Summary {
		String file_name;
		String format; // `JSON`.
		String size; // `31 KiB`.
		String content; // `200 records`, `2 lists · 5 records`, `4 values`, or why it is not read.
		String layout; // The `<name>_data_layout.<ext>` file next to it, empty when there is none.
		PackedStringArray columns; // The names of the preview table (the first PREVIEW_COLUMNS names of the first record).
		Vector<PackedStringArray> rows; // The first PREVIEW_RECORDS records, one text per column.
		int record_count = 0;
		bool numbers[PREVIEW_COLUMNS] = {}; // The column holds numbers (right aligned).
		bool ok = false;
	};

	// `p_unsaved_text`: the text of the document while it has unsaved edits (#871, U13); read instead of the disk.
	static Summary summarize(const String &p_path, const String &p_unsaved_text = String(), bool p_unsaved = false);
	static String format_size(int64_t p_bytes);
	// The preview as a control; the Inspector shows it in place of the properties.
	static Control *create_preview(const Summary &p_summary);

	virtual bool can_handle(Object *p_object) override;
	virtual void parse_begin(Object *p_object) override;
	virtual bool parse_property(Object *p_object, const Variant::Type p_type, const String &p_path, const PropertyHint p_hint, const String &p_hint_text, const BitField<PropertyUsageFlags> p_usage, const bool p_wide = false) override { return true; }
};
