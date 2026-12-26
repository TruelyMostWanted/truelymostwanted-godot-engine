/**************************************************************************/
/*  bitmask_edit_editor_plugin.h                                          */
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

#include "editor/inspector/editor_inspector.h"
#include "editor/plugins/editor_plugin.h"
#include "scene/gui/container.h"

class BitmaskEdit;

// The cells below the name of the property: 16 in a row, or 8 if the inspector is too narrow.
// It asks only for the room of 8, so that the dock does not get wider when a BitmaskEdit is selected.
class EditorBitmaskCells : public Container {
	GDCLASS(EditorBitmaskCells, Container);

	BitmaskEdit *edit = nullptr;

	float _get_margin() const;
	float _get_cells_width(int p_columns) const;

protected:
	void _notification(int p_what);

public:
	static constexpr int COLUMNS = 16;
	static constexpr int NARROW_COLUMNS = 8;

	virtual Size2 get_minimum_size() const override;

	BitmaskEdit *get_edit() const { return edit; }

	EditorBitmaskCells();
};

// `BitmaskEdit.value` or `BitmaskEdit.high_value`. A number field is not exact above 2^53.
class EditorPropertyBitmaskEdit : public EditorProperty {
	GDCLASS(EditorPropertyBitmaskEdit, EditorProperty);

	static constexpr int FIRST_HIGH_BIT_NUMBER = 65;

	BitmaskEdit *edit = nullptr;
	bool is_high = false;
	int cached_bit_count = 0;

	void _update_names();
	void _value_changed(int64_t p_value);

protected:
	virtual void _set_read_only(bool p_read_only) override;

public:
	BitmaskEdit *get_edit() const { return edit; }

	virtual void update_property() override;
	// The cells also follow bit_count, which does not build the inspector again.
	virtual void update_cache() override;
	virtual bool is_cache_valid() const override;

	EditorPropertyBitmaskEdit(bool p_is_high = false);
};

class EditorInspectorPluginBitmaskEdit : public EditorInspectorPlugin {
	GDCLASS(EditorInspectorPluginBitmaskEdit, EditorInspectorPlugin);

public:
	virtual bool can_handle(Object *p_object) override;
	virtual bool parse_property(Object *p_object, const Variant::Type p_type, const String &p_path, const PropertyHint p_hint, const String &p_hint_text, const BitField<PropertyUsageFlags> p_usage, const bool p_wide = false) override;
};

class BitmaskEditEditorPlugin : public EditorPlugin {
	GDCLASS(BitmaskEditEditorPlugin, EditorPlugin);

public:
	virtual String get_plugin_name() const override { return "BitmaskEdit"; }

	BitmaskEditEditorPlugin();
};
