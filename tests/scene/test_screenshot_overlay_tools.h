/**************************************************************************/
/*  test_screenshot_overlay_tools.h                                       */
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

#include "core/error/error_macros.h"
#include "core/string/ustring.h"
#include "servers/text/text_server.h"

namespace TestScreenshotOverlay {

// A build without a text server has no letters. The overlay is made of letters, so its answer is a message, and the picture
// stays as it was.
inline bool has_text_server() {
	const TextServerManager *manager = TextServerManager::get_singleton();
	const Ref<TextServer> text_server = manager ? manager->get_primary_interface() : Ref<TextServer>();
	return text_server.is_valid() && text_server->has_feature(TextServer::FEATURE_SIMPLE_LAYOUT);
}

// Remembers all messages, so a test can tell the one that has to be there from the others.
class MessageRecorder {
	ErrorHandlerList handler;

	static void _add_message(void *p_self, const char *p_func, const char *p_file, int p_line, const char *p_error, const char *p_message, bool p_editor_notify, ErrorHandlerType p_type) {
		((MessageRecorder *)p_self)->messages += String::utf8(p_error) + String::utf8(p_message) + "\n";
	}

public:
	String messages;

	// The message about the missing text server, once, and no other.
	bool has_only_text_server_message() const { return messages.count("\n") == 1 && messages.contains("needs a text server"); }

	MessageRecorder() {
		handler.errfunc = _add_message;
		handler.userdata = this;
		add_error_handler(&handler);
	}
	~MessageRecorder() { remove_error_handler(&handler); }
};

} // namespace TestScreenshotOverlay
