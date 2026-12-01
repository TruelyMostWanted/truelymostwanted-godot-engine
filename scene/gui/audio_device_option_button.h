/**************************************************************************/
/*  audio_device_option_button.h                                          */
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

#include "core/variant/binder_common.h"
#include "scene/gui/option_button.h"

// A device menu (#500): an OptionButton that lists "Default" and the audio devices of the system
// (AudioServer.get_output_device_list() or get_input_device_list(), by `device_kind`). The list is rebuilt when the
// button enters the tree and each time its popup opens, so a device plugged in meanwhile shows up. From 8 entries
// on the popup shows a search field. Selecting an entry emits `device_selected`; with `apply_to_settings` it also
// sets AudioDeviceSettingsServer.output_device / input_device, and the selection follows their `*_changed` signals.
// The stored `device` stays in the list even when the system does not report it (unplugged). In the editor the
// list stays empty: its items would be saved into the scene.
class AudioDeviceOptionButton : public OptionButton {
	GDCLASS(AudioDeviceOptionButton, OptionButton);

public:
	enum Kind {
		KIND_OUTPUT,
		KIND_INPUT,
	};

	// Number of entries from which the popup shows its search field.
	static constexpr int SEARCH_MIN_ITEM_COUNT = 8;

private:
	Kind kind = KIND_OUTPUT;
	String device = "Default";
	bool apply_to_settings = false;
	bool connected = false;

	void _on_item_selected(int p_idx);
	void _on_settings_changed(const String &p_device, int p_kind);
	void _on_about_to_popup();
	void _select_device_item();
	void _refresh_if_inside_tree();

protected:
	void _notification(int p_what);
	static void _bind_methods();

public:
	// The devices of the system for `p_kind`: "Default" first, each name once.
	static PackedStringArray get_system_devices(Kind p_kind);

	void set_device_kind(Kind p_kind);
	Kind get_device_kind() const;
	void set_device(const String &p_device);
	String get_device() const;
	void set_apply_to_settings(bool p_apply);
	bool is_applying_to_settings() const;

	// Rebuilds the list from the devices of the system.
	void refresh();
	PackedStringArray get_devices() const;

	AudioDeviceOptionButton();
};

VARIANT_ENUM_CAST(AudioDeviceOptionButton::Kind);
