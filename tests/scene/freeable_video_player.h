/**************************************************************************/
/*  freeable_video_player.h                                               */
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

#include "scene/gui/video_stream_player.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "tests/test_macros.h"

// A player in the tree that a handler of its own signals may free. `Object` still writes into the object after
// such a handler, so the memory stays until the end of the test. A game has no such memory: it uses `queue_free()`.
class FreeableVideoPlayer {
	alignas(VideoStreamPlayer) uint8_t memory[sizeof(VideoStreamPlayer)];
	bool is_freed = false;

	static void _on_error(void *p_self, const char *p_func, const char *p_file, int p_line, const char *p_error, const char *p_message, bool p_editor_notify, ErrorHandlerType p_type) {
		if (String::utf8(p_error).contains(SIGNAL_ERROR)) {
			static_cast<FreeableVideoPlayer *>(p_self)->signal_errors++;
		}
	}

public:
	// The error of `Object` for one that is freed in its own signal.
	static constexpr const char *SIGNAL_ERROR = "was freed or unreferenced while a signal is being emitted from it";

	VideoStreamPlayer *node = memnew_placement(memory, VideoStreamPlayer);
	int signal_errors = 0;

	// As `memdelete()`, but without giving the memory back.
	void free() {
		if (is_freed) {
			return;
		}
		is_freed = true;
		ErrorHandlerList handler;
		handler.errfunc = _on_error;
		handler.userdata = this;
		add_error_handler(&handler);
		if (predelete_handler(node)) {
			node->~VideoStreamPlayer();
		}
		remove_error_handler(&handler);
	}

	FreeableVideoPlayer() {
		SceneTree::get_singleton()->get_root()->add_child(node);
	}

	~FreeableVideoPlayer() {
		free();
	}
};
