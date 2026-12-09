/**************************************************************************/
/*  gpu_option_button.cpp                                                 */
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

#include "gpu_option_button.h"

#include "core/config/engine.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "servers/rendering/rendering_context_driver.h"
#include "servers/rendering/rendering_device.h"
#include "servers/rendering/rendering_server.h"
#include "servers/settings/window_settings_server.h"

PackedStringArray GPUOptionButton::get_adapter_names() {
	PackedStringArray names;
	const RenderingServer *rendering_server = RenderingServer::get_singleton();
	const RenderingDevice *device = rendering_server != nullptr ? rendering_server->get_rendering_device() : nullptr;
	const RenderingContextDriver *context = device != nullptr ? device->get_context_driver() : nullptr;
	if (context == nullptr) {
		return names;
	}
	for (uint32_t i = 0; i < context->device_get_count(); i++) {
		names.push_back(context->device_get(i).name);
	}
	return names;
}

void GPUOptionButton::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_ENTER_TREE: {
			WindowSettingsServer *settings = WindowSettingsServer::get_singleton();
			if (settings != nullptr && !connected && !Engine::get_singleton()->is_editor_hint()) {
				settings->connect(SNAME("gpu_index_changed"), callable_mp(this, &GPUOptionButton::_on_settings_changed));
				connected = true;
			}
			refresh();
		} break;

		case NOTIFICATION_EXIT_TREE: {
			WindowSettingsServer *settings = WindowSettingsServer::get_singleton();
			if (settings != nullptr && connected) {
				settings->disconnect(SNAME("gpu_index_changed"), callable_mp(this, &GPUOptionButton::_on_settings_changed));
			}
			connected = false;
		} break;
	}
}

void GPUOptionButton::_on_settings_changed(int p_index) {
	if (apply_to_settings && p_index != gpu_index) {
		gpu_index = p_index;
		refresh();
	}
}

void GPUOptionButton::_on_item_selected(int p_idx) {
	if (Engine::get_singleton()->is_editor_hint() || p_idx < 0) {
		return;
	}
	gpu_index = get_item_metadata(p_idx);
	WindowSettingsServer *settings = WindowSettingsServer::get_singleton();
	if (apply_to_settings && settings != nullptr) {
		settings->set_gpu_index(gpu_index);
		gpu_index = settings->get_gpu_index();
		refresh();
	}
	emit_signal(SNAME("gpu_selected"), gpu_index);
}

void GPUOptionButton::_refresh_if_inside_tree() {
	if (is_inside_tree()) {
		refresh();
	}
}

void GPUOptionButton::refresh() {
	if (Engine::get_singleton()->is_editor_hint()) {
		return;
	}
	const WindowSettingsServer *settings = WindowSettingsServer::get_singleton();
	if (apply_to_settings && settings != nullptr) {
		gpu_index = settings->get_gpu_index();
	}
	const PackedStringArray names = get_adapter_names();
	clear();
	add_item(atr(TTRC("Automatic")));
	set_item_metadata(0, GPU_INDEX_AUTOMATIC);
	for (int i = 0; i < names.size(); i++) {
		add_item(vformat("%d: %s", i, names[i]));
		set_item_metadata(get_item_count() - 1, i);
	}
	// A stored adapter that is gone (or not known on this renderer) stays visible.
	if (gpu_index >= names.size()) {
		add_item(itos(gpu_index));
		set_item_metadata(get_item_count() - 1, gpu_index);
	}
	set_disabled(names.is_empty());
	select(gpu_index == GPU_INDEX_AUTOMATIC ? 0 : (gpu_index < names.size() ? gpu_index + 1 : get_item_count() - 1));
}

void GPUOptionButton::set_gpu_index(int p_index) {
	ERR_FAIL_COND_MSG(p_index < GPU_INDEX_AUTOMATIC, "The GPU index must be GPU_INDEX_AUTOMATIC (-1) or an adapter index.");
	if (gpu_index == p_index) {
		return;
	}
	gpu_index = p_index;
	_refresh_if_inside_tree();
}

int GPUOptionButton::get_gpu_index() const {
	return gpu_index;
}

void GPUOptionButton::set_apply_to_settings(bool p_apply) {
	if (apply_to_settings != p_apply) {
		apply_to_settings = p_apply;
		_refresh_if_inside_tree();
	}
}

bool GPUOptionButton::is_applying_to_settings() const {
	return apply_to_settings;
}

void GPUOptionButton::_bind_methods() {
	ClassDB::bind_static_method("GPUOptionButton", D_METHOD("get_adapter_names"), &GPUOptionButton::get_adapter_names);

	ClassDB::bind_method(D_METHOD("set_gpu_index", "index"), &GPUOptionButton::set_gpu_index);
	ClassDB::bind_method(D_METHOD("get_gpu_index"), &GPUOptionButton::get_gpu_index);
	ClassDB::bind_method(D_METHOD("set_apply_to_settings", "apply"), &GPUOptionButton::set_apply_to_settings);
	ClassDB::bind_method(D_METHOD("is_applying_to_settings"), &GPUOptionButton::is_applying_to_settings);
	ClassDB::bind_method(D_METHOD("refresh"), &GPUOptionButton::refresh);

	ADD_PROPERTY(PropertyInfo(Variant::INT, "gpu_index", PROPERTY_HINT_RANGE, "-1,16,1,or_greater"), "set_gpu_index", "get_gpu_index");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "apply_to_settings"), "set_apply_to_settings", "is_applying_to_settings");

	ADD_SIGNAL(MethodInfo("gpu_selected", PropertyInfo(Variant::INT, "index")));

	BIND_CONSTANT(GPU_INDEX_AUTOMATIC);
}

GPUOptionButton::GPUOptionButton() {
	connect(SNAME("item_selected"), callable_mp(this, &GPUOptionButton::_on_item_selected));
}
