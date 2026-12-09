/**************************************************************************/
/*  http_request_target_editor_plugin.cpp                                 */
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

#include "http_request_target_editor_plugin.h"

#include "core/core_string_names.h"
#include "core/object/callable_mp.h"
#include "editor/docks/inspector_dock.h"
#include "editor/editor_data.h"
#include "editor/editor_node.h"
#include "editor/themes/editor_scale.h"
#include "scene/gui/label.h"
#include "scene/gui/text_edit.h"
#include "scene/main/http_request.h"

static const char *_method_names[HTTPClient::METHOD_MAX] = { "GET", "HEAD", "POST", "PUT", "DELETE", "OPTIONS", "TRACE", "CONNECT", "PATCH" };

String HTTPRequestTargetPreview::_get_options_preview() const {
	// The node whose `target` is this resource supplies the inherited values, when it is selected.
	HTTPRequest *node = nullptr;
	EditorNode *editor = EditorNode::get_singleton();
	if (editor) {
		for (Node *selected : editor->get_editor_selection()->get_top_selected_node_list()) {
			HTTPRequest *request = Object::cast_to<HTTPRequest>(selected);
			if (request && request->get_target() == target) {
				node = request;
				break;
			}
		}
	}
	String options;
	if (target->get_timeout() != HTTPRequestTarget::TIMEOUT_INHERIT) {
		options += vformat(TTR("timeout %s s"), target->get_timeout()) + "\n";
	} else if (node) {
		options += vformat(TTR("timeout %s s from the node"), node->get_timeout()) + "\n";
	} else {
		options += TTR("timeout inherited from the node") + "\n";
	}
	if (target->get_max_redirects() != HTTPRequestTarget::MAX_REDIRECTS_INHERIT) {
		options += vformat(TTR("max_redirects %d"), target->get_max_redirects()) + "\n";
	} else if (node) {
		options += vformat(TTR("max_redirects %d from the node"), node->get_max_redirects()) + "\n";
	} else {
		options += TTR("max_redirects inherited from the node") + "\n";
	}
	if (target->get_gzip() != HTTPRequestTarget::GZIP_MODE_INHERIT) {
		options += vformat(TTR("gzip %s"), target->get_gzip() == HTTPRequestTarget::GZIP_MODE_ON ? TTR("on") : TTR("off")) + "\n";
	} else if (node) {
		options += vformat(TTR("gzip %s from the node"), node->is_accepting_gzip() ? TTR("on") : TTR("off")) + "\n";
	} else {
		options += TTR("gzip inherited from the node") + "\n";
	}
	return options;
}

void HTTPRequestTargetPreview::_update_preview() {
	if (target.is_null()) {
		return;
	}

	const int method = int(target->get_method());
	String preview = String(method >= 0 && method < HTTPClient::METHOD_MAX ? _method_names[method] : "?") + " " + target->build_url() + "\n";
	for (const String &header : target->build_headers()) {
		preview += header + "\n";
	}

	const PackedByteArray body = target->build_body();
	if (!body.is_empty()) {
		preview += "\n";
		if (target->get_body_type() == HTTPRequestTarget::BODY_TYPE_BINARY) {
			preview += vformat(TTR("(%d bytes of binary data)"), body.size());
		} else {
			preview += String::utf8(reinterpret_cast<const char *>(body.ptr()), body.size());
		}
	}
	preview += "\n" + _get_options_preview();
	text->set_text(preview);
}

void HTTPRequestTargetPreview::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_ENTER_TREE: {
			if (target.is_valid() && !target->is_connected(CoreStringName(changed), callable_mp(this, &HTTPRequestTargetPreview::_update_preview))) {
				target->connect(CoreStringName(changed), callable_mp(this, &HTTPRequestTargetPreview::_update_preview));
			}
			// The inherited values come from the selected node: follow its edits and the selection.
			if (EditorNode::get_singleton()) {
				EditorNode::get_singleton()->get_editor_selection()->connect(SNAME("selection_changed"), callable_mp(this, &HTTPRequestTargetPreview::_update_preview));
			}
			if (InspectorDock::get_singleton()) {
				InspectorDock::get_inspector_singleton()->connect(SNAME("property_edited"), callable_mp(this, &HTTPRequestTargetPreview::_update_preview).unbind(1));
			}
			_update_preview();
		} break;

		case NOTIFICATION_EXIT_TREE: {
			if (target.is_valid() && target->is_connected(CoreStringName(changed), callable_mp(this, &HTTPRequestTargetPreview::_update_preview))) {
				target->disconnect(CoreStringName(changed), callable_mp(this, &HTTPRequestTargetPreview::_update_preview));
			}
			if (EditorNode::get_singleton()) {
				EditorNode::get_singleton()->get_editor_selection()->disconnect(SNAME("selection_changed"), callable_mp(this, &HTTPRequestTargetPreview::_update_preview));
			}
			if (InspectorDock::get_singleton()) {
				InspectorDock::get_inspector_singleton()->disconnect(SNAME("property_edited"), callable_mp(this, &HTTPRequestTargetPreview::_update_preview).unbind(1));
			}
		} break;
	}
}

HTTPRequestTargetPreview::HTTPRequestTargetPreview(const Ref<HTTPRequestTarget> &p_target) {
	target = p_target;

	title = memnew(Label);
	title->set_text(TTR("Request Preview (without placeholder values)"));
	add_child(title);

	text = memnew(TextEdit);
	text->set_editable(false);
	text->set_line_wrapping_mode(TextEdit::LINE_WRAPPING_BOUNDARY);
	text->set_custom_minimum_size(Size2(0, 120 * EDSCALE));
	add_child(text);
}

bool EditorInspectorPluginHTTPRequestTarget::can_handle(Object *p_object) {
	return Object::cast_to<HTTPRequestTarget>(p_object) != nullptr;
}

void EditorInspectorPluginHTTPRequestTarget::parse_end(Object *p_object) {
	Ref<HTTPRequestTarget> target(Object::cast_to<HTTPRequestTarget>(p_object));
	if (target.is_null()) {
		return;
	}
	add_custom_control(memnew(HTTPRequestTargetPreview(target)));
}

HTTPRequestTargetEditorPlugin::HTTPRequestTargetEditorPlugin() {
	Ref<EditorInspectorPluginHTTPRequestTarget> plugin;
	plugin.instantiate();
	add_inspector_plugin(plugin);
}
