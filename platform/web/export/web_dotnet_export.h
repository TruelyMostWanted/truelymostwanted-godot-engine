/**************************************************************************/
/*  web_dotnet_export.h                                                   */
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

#include "editor/export/editor_export_platform.h"

// The way from the web export to the C# side of the editor, which compiles the code of the game and links it with the
// engine (`modules/mono/editor/GodotTools/GodotTools/Export/Web`). Without C# in the editor or the project, all of it
// does nothing.
class WebDotNetExport {
	static Object *_get_plugin();

public:
	// Says in one sentence what is missing on this computer. Empty: nothing.
	static String find_problem();
	static bool can_install_tools();
	static void install_tools(const Callable &p_finished);

	// Returns the folder with `program.js` and `program.wasm`. Empty: an error, which is a message of the platform, or
	// the user canceled.
	static String build_program(EditorExportPlatform *p_platform, const String &p_template_path, bool p_debug, bool p_quick, int p_step_count);

	static Error make_empty_dir(const String &p_dir);
	static void remove_dir(const String &p_dir);
	static uint64_t get_dir_size(const String &p_dir);
	static Error copy_page(const String &p_from, const String &p_to);
	static Error pack_page(const String &p_from, const String &p_page, const String &p_zip_path);
};
