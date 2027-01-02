/**************************************************************************/
/*  vehicle_body_3d_editor_plugin.h                                       */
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

class VehicleBody3D;
class VehicleWheel3D;

// A wheel shows the set it drives with, read only, in place of its own values. Buttons create data and sets with the
// values driven with now.
class EditorInspectorPluginVehicleBody3D : public EditorInspectorPlugin {
	GDCLASS(EditorInspectorPluginVehicleBody3D, EditorInspectorPlugin);

	static Vector<VehicleWheel3D *> _get_wheels(Object *p_object);
	static String _get_used_set_text(const VehicleWheel3D *p_wheel);

	void _add_note(const String &p_text);
	void _add_button(const String &p_text, const Callable &p_pressed, bool p_is_read_only = false);

	void _create_vehicle_data(ObjectID p_vehicle);
	void _fill_wheels(ObjectID p_vehicle);
	void _fill_rear_wheels(ObjectID p_vehicle);
	void _create_wheel_data(ObjectID p_wheel);

public:
	virtual bool can_handle(Object *p_object) override;
	virtual void parse_begin(Object *p_object) override;
	virtual void parse_category(Object *p_object, const String &p_category) override;
	virtual bool parse_property(Object *p_object, const Variant::Type p_type, const String &p_path, const PropertyHint p_hint, const String &p_hint_text, const BitField<PropertyUsageFlags> p_usage, const bool p_wide = false) override;
};

class VehicleBody3DEditorPlugin : public EditorPlugin {
	GDCLASS(VehicleBody3DEditorPlugin, EditorPlugin);

public:
	virtual String get_plugin_name() const override { return "VehicleBody3D"; }

	VehicleBody3DEditorPlugin();
};
