/**************************************************************************/
/*  csharp_setup.h                                                        */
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

#include "scene/main/node.h"

class EditorFileSystemDirectory;

// Truely (#3294): the questions about C# in this project: add it, restart, get .NET, take another project file, remove it.
// Without a display nobody is asked and nothing is printed.
class CSharpSetup : public Node {
	GDCLASS(CSharpSetup, Node);

	enum Question {
		QUESTION_ADD, // For the first C# script.
		QUESTION_ADD_FOR_FILES, // C# files were found.
		QUESTION_ADD_WITHOUT_DOTNET,
		QUESTION_RESTART,
		QUESTION_DOTNET_MISSING,
		QUESTION_USE_OTHER_FILE,
		QUESTION_ENGINE_FILES_MISSING,
		QUESTION_REMOVE,
	};

	static inline CSharpSetup *singleton = nullptr;

	uint32_t asked = 0; // One bit for each question, each comes by itself only once.
	Callable create_script; // Waits for the answer.
	bool had_scripts = false;
	bool removed_in_editor = false;

	static void _find_scripts(EditorFileSystemDirectory *p_dir, PackedStringArray &r_addons, bool &r_outside_of_addons);

	static bool _has_scripts();

	void _removed_in_editor();
	void _filesystem_changed();
	void _check_state();
	void _ask(int p_question);
	void _accepted(int p_question);
	void _canceled();
	void _leave_out(const String &p_action);
	void _change_project(int p_question, int p_scene, const Callable &p_create_script);
	void _restart();

protected:
	void _notification(int p_what);

public:
	// Asks before the first C# script is made. True: wait, `p_create_script` is called after a yes, and then the editor restarts.
	static bool ask_before_script(const Callable &p_create_script);

	CSharpSetup();
	~CSharpSetup();
};
