/**************************************************************************/
/*  resource_own_formats.h                                                */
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

#include "core/io/resource.h"
#include "core/string/string_name.h"
#include "core/templates/hash_map.h"

// Resource classes that save only in their own file formats (SQLite databases, subtitles, text and data files).
// The generic .tres/.res savers skip them, so the save dialog offers only the formats of the class (#252, #233, #612).
// A class registers once; its subclasses are covered.
// Classes registered with `p_import_extension` (AudioStreamWAV, AudioStreamMP3, ...) are also written by their importer in
// the base extension of the class (.sample, .mp3str, ...). The binary saver keeps that one path, the dialogs never offer it (#752).
class ResourceOwnFormats {
	static HashMap<StringName, bool> &_get_classes();

public:
	static void add_class(const StringName &p_class, bool p_import_extension = false);
	static void remove_class(const StringName &p_class);
	// True if the class has its own file formats: the generic .tres/.res savers refuse it and list nothing.
	static bool has(const Ref<Resource> &p_resource);
	// True if the generic binary saver still writes the base extension of the class for its importer.
	static bool has_import_extension(const Ref<Resource> &p_resource);
};
