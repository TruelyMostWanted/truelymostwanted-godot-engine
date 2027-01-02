/**************************************************************************/
/*  vehicle_body_3d_editor_plugin.cpp                                     */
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

#include "vehicle_body_3d_editor_plugin.h"

#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "editor/editor_node.h"
#include "editor/editor_undo_redo_manager.h"
#include "editor/inspector/editor_property_name_processor.h"
#include "editor/inspector/multi_node_edit.h"
#include "editor/themes/editor_scale.h"
#include "scene/3d/physics/vehicle_body_3d.h"
#include "scene/gui/box_container.h"
#include "scene/gui/label.h"

// The wheels the Inspector shows: one, or several that are selected together.
Vector<VehicleWheel3D *> EditorInspectorPluginVehicleBody3D::_get_wheels(Object *p_object) {
	Vector<VehicleWheel3D *> wheels;
	if (VehicleWheel3D *single_wheel = Object::cast_to<VehicleWheel3D>(p_object)) {
		wheels.push_back(single_wheel);
	} else if (const MultiNodeEdit *multi_node_edit = Object::cast_to<MultiNodeEdit>(p_object)) {
		const Node *scene = EditorNode::get_singleton()->get_edited_scene();
		for (int i = 0; scene && i < multi_node_edit->get_node_count(); i++) {
			VehicleWheel3D *wheel = Object::cast_to<VehicleWheel3D>(scene->get_node_or_null(multi_node_edit->get_node(i)));
			if (wheel) {
				wheels.push_back(wheel);
			}
		}
	}
	return wheels;
}

String EditorInspectorPluginVehicleBody3D::_get_used_set_text(const VehicleWheel3D *p_wheel) {
	const Ref<VehicleWheelData> used = p_wheel->get_used_wheel_data();
	if (used == p_wheel->get_wheel_data()) {
		return TTR("This wheel drives with its own set, Wheel Data. Change the values there.");
	}
	const VehicleBody3D *vehicle = Object::cast_to<VehicleBody3D>(p_wheel->get_parent());
	if (vehicle && vehicle->get_vehicle_data().is_valid() && used == vehicle->get_vehicle_data()->get_rear_wheels()) {
		return TTR("This wheel drives with the rear set of the vehicle, Vehicle Data > Rear Wheels. Change the values there.");
	}
	return TTR("This wheel drives with the set for all wheels of the vehicle, Vehicle Data > Wheels. Change the values there.");
}

void EditorInspectorPluginVehicleBody3D::_add_note(const String &p_text) {
	Label *label = memnew(Label(p_text));
	label->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
	label->set_custom_minimum_size(Size2(100 * EDSCALE, 0));
	add_custom_control(label);
}

void EditorInspectorPluginVehicleBody3D::_add_button(const String &p_text, const Callable &p_pressed, bool p_is_read_only) {
	EditorInspectorActionButton *button = memnew(EditorInspectorActionButton(p_text, SNAME("Add")));
	button->set_tooltip_text(TTR("The new values are those the vehicle drives with now."));
	button->set_disabled(p_is_read_only);
	// The Inspector deletes this button while it handles the change.
	button->connect(SceneStringName(pressed), p_pressed, CONNECT_DEFERRED);
	add_custom_control(button);
}

void EditorInspectorPluginVehicleBody3D::_create_vehicle_data(ObjectID p_vehicle) {
	VehicleBody3D *vehicle = ObjectDB::get_instance<VehicleBody3D>(p_vehicle);
	if (!vehicle) {
		return;
	}
	EditorUndoRedoManager *undo_redo = EditorUndoRedoManager::get_singleton();
	undo_redo->create_action(TTR("Create Vehicle Data"), UndoRedo::MERGE_DISABLE, vehicle);
	undo_redo->add_do_property(vehicle, "vehicle_data", vehicle->create_vehicle_data());
	undo_redo->add_undo_property(vehicle, "vehicle_data", vehicle->get_vehicle_data());
	undo_redo->commit_action();
}

// A rear that differs gets its own set too, so that the vehicle drives on as before.
void EditorInspectorPluginVehicleBody3D::_fill_wheels(ObjectID p_vehicle) {
	const VehicleBody3D *vehicle = ObjectDB::get_instance<VehicleBody3D>(p_vehicle);
	if (!vehicle || vehicle->get_vehicle_data().is_null()) {
		return;
	}
	VehicleData *target = vehicle->get_vehicle_data().ptr();
	const Ref<VehicleData> created = vehicle->create_vehicle_data();
	EditorUndoRedoManager *undo_redo = EditorUndoRedoManager::get_singleton();
	undo_redo->create_action(TTR("Fill Wheels of Vehicle Data"), UndoRedo::MERGE_DISABLE, target);
	undo_redo->add_do_property(target, "wheels", created->get_wheels());
	undo_redo->add_undo_property(target, "wheels", target->get_wheels());
	if (target->get_rear_wheels().is_null() && created->get_rear_wheels().is_valid()) {
		undo_redo->add_do_property(target, "rear_wheels", created->get_rear_wheels());
		undo_redo->add_undo_property(target, "rear_wheels", Ref<VehicleWheelData>());
	}
	undo_redo->commit_action();
}

void EditorInspectorPluginVehicleBody3D::_fill_rear_wheels(ObjectID p_vehicle) {
	const VehicleBody3D *vehicle = ObjectDB::get_instance<VehicleBody3D>(p_vehicle);
	if (!vehicle || vehicle->get_vehicle_data().is_null()) {
		return;
	}
	VehicleData *target = vehicle->get_vehicle_data().ptr();
	Ref<VehicleWheelData> rear_wheels = vehicle->create_wheel_data(false);
	if (rear_wheels.is_null()) {
		rear_wheels = vehicle->create_vehicle_data()->get_wheels(); // No wheel at the rear yet.
	}
	EditorUndoRedoManager *undo_redo = EditorUndoRedoManager::get_singleton();
	undo_redo->create_action(TTR("Fill Rear Wheels of Vehicle Data"), UndoRedo::MERGE_DISABLE, target);
	undo_redo->add_do_property(target, "rear_wheels", rear_wheels);
	undo_redo->add_undo_property(target, "rear_wheels", target->get_rear_wheels());
	undo_redo->commit_action();
}

void EditorInspectorPluginVehicleBody3D::_create_wheel_data(ObjectID p_wheel) {
	VehicleWheel3D *wheel = ObjectDB::get_instance<VehicleWheel3D>(p_wheel);
	if (!wheel) {
		return;
	}
	Ref<VehicleWheelData> wheel_data;
	wheel_data.instantiate();
	wheel_data->set_values(wheel->get_used_values());
	EditorUndoRedoManager *undo_redo = EditorUndoRedoManager::get_singleton();
	undo_redo->create_action(TTR("Create Wheel Data"), UndoRedo::MERGE_DISABLE, wheel);
	undo_redo->add_do_property(wheel, "wheel_data", wheel_data);
	undo_redo->add_undo_property(wheel, "wheel_data", wheel->get_wheel_data());
	undo_redo->commit_action();
}

bool EditorInspectorPluginVehicleBody3D::can_handle(Object *p_object) {
	return Object::cast_to<VehicleBody3D>(p_object) || !_get_wheels(p_object).is_empty();
}

void EditorInspectorPluginVehicleBody3D::parse_begin(Object *p_object) {
	if (!Object::cast_to<MultiNodeEdit>(p_object)) {
		return;
	}
	for (const VehicleWheel3D *wheel : _get_wheels(p_object)) {
		if (wheel->get_used_wheel_data().is_valid()) {
			_add_note(TTR("Some of these wheels drive with a set of data. Select one wheel to see its values."));
			return;
		}
	}
}

void EditorInspectorPluginVehicleBody3D::parse_category(Object *p_object, const String &p_category) {
	const ObjectID id = p_object->get_instance_id();
	const VehicleWheel3D *wheel = Object::cast_to<VehicleWheel3D>(p_object);
	if (wheel && p_category == "VehicleWheel3D") {
		if (wheel->get_used_wheel_data().is_valid()) {
			_add_note(_get_used_set_text(wheel));
		}
		if (wheel->get_wheel_data().is_null()) {
			_add_button(TTR("Create Wheel Data"), callable_mp(this, &EditorInspectorPluginVehicleBody3D::_create_wheel_data).bind(id));
		}
		return;
	}

	const VehicleBody3D *vehicle = Object::cast_to<VehicleBody3D>(p_object);
	if (!vehicle || p_category != "VehicleBody3D") {
		return;
	}
	const Ref<VehicleData> vehicle_data = vehicle->get_vehicle_data();
	if (vehicle_data.is_null()) {
		_add_button(TTR("Create Vehicle Data"), callable_mp(this, &EditorInspectorPluginVehicleBody3D::_create_vehicle_data).bind(id));
	} else if (vehicle_data->get_wheels().is_null()) {
		_add_button(TTR("Fill Wheels"), callable_mp(this, &EditorInspectorPluginVehicleBody3D::_fill_wheels).bind(id), EditorNode::get_singleton()->is_resource_read_only(vehicle_data));
	} else if (vehicle_data->get_rear_wheels().is_null()) {
		_add_button(TTR("Fill Rear Wheels"), callable_mp(this, &EditorInspectorPluginVehicleBody3D::_fill_rear_wheels).bind(id), EditorNode::get_singleton()->is_resource_read_only(vehicle_data));
	}
}

bool EditorInspectorPluginVehicleBody3D::parse_property(Object *p_object, const Variant::Type p_type, const String &p_path, const PropertyHint p_hint, const String &p_hint_text, const BitField<PropertyUsageFlags> p_usage, const bool p_wide) {
	PropertyInfo info;
	if (p_type != Variant::FLOAT || !ClassDB::get_property_info(VehicleWheelData::get_class_static(), p_path, &info)) {
		return false;
	}
	const Vector<VehicleWheel3D *> wheels = _get_wheels(p_object);
	if (!Object::cast_to<VehicleWheel3D>(p_object)) {
		for (const VehicleWheel3D *wheel : wheels) {
			if (wheel->get_used_wheel_data().is_valid()) {
				return true; // A value typed for all of them would have no effect here.
			}
		}
		return false;
	}
	const Ref<VehicleWheelData> used = wheels[0]->get_used_wheel_data();
	if (used.is_null()) {
		return false;
	}

	EditorProperty *editor = EditorInspector::instantiate_property_editor(used.ptr(), info.type, info.name, info.hint, info.hint_string, info.usage, p_wide);
	ERR_FAIL_NULL_V(editor, false);
	editor->set_object_and_property(used.ptr(), info.name);
	// The group of the Inspector holds the first word: "Suspension", "Stiffness".
	editor->set_label(EditorPropertyNameProcessor::get_singleton()->process_name(p_path.substr(p_path.find_char('_') + 1), EditorPropertyNameProcessor::get_default_inspector_style(), p_path, VehicleWheelData::get_class_static()));
	editor->set_read_only(true);
	editor->set_selectable(false);
	editor->update_property();
	used->connect_changed(callable_mp(editor, &EditorProperty::update_property));

	// Inside a box, because the Inspector would connect an `EditorProperty` of its own with the wheel.
	VBoxContainer *box = memnew(VBoxContainer);
	box->set_meta(SNAME("_used_wheel_data"), used); // The editor only knows a pointer.
	box->add_child(editor);
	add_custom_control(box);
	return true;
}

VehicleBody3DEditorPlugin::VehicleBody3DEditorPlugin() {
	Ref<EditorInspectorPluginVehicleBody3D> inspector_plugin;
	inspector_plugin.instantiate();
	add_inspector_plugin(inspector_plugin);
}
