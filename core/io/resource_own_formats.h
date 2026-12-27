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
#include "core/templates/hash_set.h"

// Resource classes that have their own file formats (#252, #233, #612, #752). A class registers once; its subclasses are covered.
// SCOPE_EVERYWHERE (our classes: TextFile and data files, Subtitle, SQLiteDatabase): the generic .tres/.res savers refuse
// the class, in code and in the editor.
// SCOPE_EDITOR_DIALOGS (Godot's classes: AudioStreamWAV, AudioStreamMP3, X509Certificate, ...): ResourceSaver.save() still
// writes .tres/.res (and the importer extension such as .sample); only the editor's save dialog lists the own formats alone.
// A class registered with `p_creatable = false` has no saver of its own, so "New Resource" does not offer it.
class ResourceOwnFormats {
public:
	enum Scope {
		SCOPE_EVERYWHERE,
		SCOPE_EDITOR_DIALOGS,
	};

private:
	struct Entry {
		Scope scope = SCOPE_EVERYWHERE;
		bool creatable = true;
	};

	static HashMap<StringName, Entry> &_get_classes();
	static const Entry *_find(const Ref<Resource> &p_resource);

public:
	static void add_class(const StringName &p_class, Scope p_scope = SCOPE_EVERYWHERE, bool p_creatable = true);
	static void remove_class(const StringName &p_class);
	// True if the generic .tres/.res savers refuse the resource and list nothing for it (SCOPE_EVERYWHERE).
	static bool is_refused_by_generic_savers(const Ref<Resource> &p_resource);
	// Lists each extension once in a save dialog and never .fontdata. Of a registered resource it also removes .tres, .res and
	// the base extension of the class.
	static void filter_dialog_extensions(const Ref<Resource> &p_resource, List<String> *r_extensions);
	// Classes that "New Resource" hides: registered with `p_creatable = false`.
	static void get_uncreatable_classes(HashSet<StringName> *r_classes);
};
