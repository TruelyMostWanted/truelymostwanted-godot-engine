/**************************************************************************/
/*  audio_device_property.cpp                                             */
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

#include "audio_device_property.h"

#include "core/object/callable_mp.h"
#include "editor/themes/editor_scale.h"
#include "scene/gui/audio_device_option_button.h"
#include "scene/gui/box_container.h"
#include "scene/gui/button.h"
#include "scene/gui/line_edit.h"
#include "scene/gui/popup_menu.h"
#include "scene/scene_string_names.h"
#include "servers/settings/audio_settings.h"

void EditorPropertyAudioDevice::_commit() {
	const String device = line_edit->get_text().strip_edges();
	if (device != String(get_edited_property_value())) {
		emit_changed(get_edited_property(), device);
	}
}

void EditorPropertyAudioDevice::_text_submitted(const String &p_text) {
	_commit();
}

void EditorPropertyAudioDevice::_open_menu() {
	menu->clear();
	const String current = line_edit->get_text().strip_edges();
	for (const String &device : AudioDeviceOptionButton::get_system_devices(input ? AudioDeviceOptionButton::KIND_INPUT : AudioDeviceOptionButton::KIND_OUTPUT)) {
		menu->add_radio_check_item(device);
		menu->set_item_checked(menu->get_item_count() - 1, device == current);
	}
	menu->popup(Rect2i(search_button->get_screen_position() + Vector2(0, search_button->get_size().height), Size2()));
}

void EditorPropertyAudioDevice::_device_picked(int p_idx) {
	line_edit->set_text(menu->get_item_text(p_idx));
	_commit();
}

void EditorPropertyAudioDevice::update_property() {
	const String device = get_edited_property_value();
	if (line_edit->get_text() != device) {
		line_edit->set_text(device);
	}
	line_edit->set_editable(!is_read_only());
	search_button->set_disabled(is_read_only());
}

void EditorPropertyAudioDevice::_notification(int p_what) {
	if (p_what == NOTIFICATION_THEME_CHANGED) {
		search_button->set_button_icon(get_editor_theme_icon(SNAME("Search")));
	}
}

EditorPropertyAudioDevice::EditorPropertyAudioDevice(bool p_input) {
	input = p_input;
	HBoxContainer *box = memnew(HBoxContainer);
	add_child(box);
	line_edit = memnew(LineEdit);
	line_edit->set_h_size_flags(SIZE_EXPAND_FILL);
	line_edit->set_placeholder(TTR("Default"));
	line_edit->connect(SceneStringName(text_submitted), callable_mp(this, &EditorPropertyAudioDevice::_text_submitted));
	line_edit->connect(SceneStringName(focus_exited), callable_mp(this, &EditorPropertyAudioDevice::_commit));
	box->add_child(line_edit);
	add_focusable(line_edit);
	search_button = memnew(Button);
	search_button->set_flat(true);
	search_button->set_tooltip_text(TTR("Pick a device of the system"));
	search_button->connect(SceneStringName(pressed), callable_mp(this, &EditorPropertyAudioDevice::_open_menu));
	box->add_child(search_button);
	menu = memnew(PopupMenu);
	menu->set_search_bar_enabled(true);
	menu->set_search_bar_min_item_count(AudioDeviceOptionButton::SEARCH_MIN_ITEM_COUNT);
	menu->connect(SceneStringName(id_pressed), callable_mp(this, &EditorPropertyAudioDevice::_device_picked));
	add_child(menu);
}

bool EditorInspectorPluginAudioDevice::can_handle(Object *p_object) {
	return Object::cast_to<AudioDeviceSettings>(p_object) != nullptr;
}

bool EditorInspectorPluginAudioDevice::parse_property(Object *p_object, const Variant::Type p_type, const String &p_path, const PropertyHint p_hint, const String &p_hint_text, const BitField<PropertyUsageFlags> p_usage, const bool p_wide) {
	if (p_type != Variant::STRING || (p_path != "output_device" && p_path != "input_device") || Object::cast_to<AudioDeviceSettings>(p_object) == nullptr) {
		return false;
	}
	add_property_editor(p_path, memnew(EditorPropertyAudioDevice(p_path == "input_device")));
	return true;
}

AudioDeviceEditorPlugin::AudioDeviceEditorPlugin() {
	Ref<EditorInspectorPluginAudioDevice> plugin;
	plugin.instantiate();
	add_inspector_plugin(plugin);
}
